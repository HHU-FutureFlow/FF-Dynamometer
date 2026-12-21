use crate::protocol::{self, FrameParser, LiveSample};
use serialport::{SerialPort, SerialPortType};
use std::collections::VecDeque;
use std::io::{Read, Write};
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::mpsc::{self, RecvTimeoutError, Sender};
use std::sync::{Arc, Mutex};
use std::thread;
use std::time::{Duration, SystemTime, UNIX_EPOCH};

#[derive(Debug, Clone)]
pub struct PortEntry {
    pub path: String,
    pub note: String,
    pub friendly_name: String,
    pub is_likely_device: bool,
    pub is_usb: bool,
    pub verified_fw: Option<String>,
}

#[derive(Debug, Clone)]
pub struct RawPacket {
    pub dir: &'static str,
    pub cmd: Option<u8>,
    pub len: usize,
    pub hex: String,
    pub ts_ms: u64,
}

pub enum SerialEvent {
    Status { connected: bool, port: Option<String> },
    Live(LiveSample),
    Raw(RawPacket),
    Log(String),
}

struct PendingCmd {
    rcmd: u8,
    tx: Sender<Result<Vec<u8>, String>>,
}

struct ActiveConn {
    port_path: String,
    writer: Arc<Mutex<Box<dyn SerialPort>>>,
    stop: Arc<AtomicBool>,
    handle: Option<thread::JoinHandle<()>>,
}

#[derive(Clone)]
pub struct SerialManager {
    active: Arc<Mutex<Option<ActiveConn>>>,
    pending: Arc<Mutex<VecDeque<PendingCmd>>>,
    sink: Arc<dyn Fn(SerialEvent) + Send + Sync>,
}

fn now_ms() -> u64 {
    SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .map(|d| d.as_millis() as u64)
        .unwrap_or(0)
}

fn format_hex(data: &[u8]) -> String {
    use std::fmt::Write;
    let mut out = String::with_capacity(data.len() * 3);
    for (i, b) in data.iter().enumerate() {
        if i > 0 {
            out.push(' ');
        }
        let _ = write!(&mut out, "{b:02X}");
    }
    out
}

impl SerialManager {
    pub fn new(sink: Arc<dyn Fn(SerialEvent) + Send + Sync>) -> Self {
        Self {
            active: Arc::new(Mutex::new(None)),
            pending: Arc::new(Mutex::new(VecDeque::new())),
            sink,
        }
    }

    pub fn list_ports(&self) -> Vec<PortEntry> {
        let Ok(ports) = serialport::available_ports() else {
            return Vec::new();
        };
        let mut list: Vec<PortEntry> = ports
            .into_iter()
            .map(|p| {
                let (mfg, prod, vid, pid, is_usb, fallback_note) = match p.port_type {
                    SerialPortType::UsbPort(info) => (
                        info.manufacturer.unwrap_or_default(),
                        info.product.unwrap_or_default(),
                        format!("{:04x}", info.vid),
                        format!("{:04x}", info.pid),
                        true,
                        "USB 串口",
                    ),
                    SerialPortType::BluetoothPort => (
                        String::new(),
                        String::new(),
                        String::new(),
                        String::new(),
                        false,
                        "蓝牙串口",
                    ),
                    SerialPortType::PciPort => (
                        String::new(),
                        String::new(),
                        String::new(),
                        String::new(),
                        false,
                        "PCI 串口",
                    ),
                    SerialPortType::Unknown => (
                        String::new(),
                        String::new(),
                        String::new(),
                        String::new(),
                        false,
                        "虚拟/系统串口",
                    ),
                };
                let lc = format!("{mfg} {prod}").to_lowercase();
                let is_likely_device = (vid == "0483" && pid == "5740")
                    || lc.contains("ff-powermeter")
                    || lc.contains("stm32");
                let note = if is_likely_device {
                    if !prod.trim().is_empty() && !prod.trim().eq_ignore_ascii_case(&p.port_name) {
                        prod.trim().to_string()
                    } else {
                        "疑似功率计 (STM32)".into()
                    }
                } else if !prod.trim().is_empty() && !prod.trim().eq_ignore_ascii_case(&p.port_name) {
                    prod.trim().to_string()
                } else if !mfg.trim().is_empty() {
                    format!("{} · {fallback_note}", mfg.trim())
                } else {
                    fallback_note.to_string()
                };
                let friendly_name = format!("{} ({note})", p.port_name);
                PortEntry {
                    path: p.port_name,
                    note,
                    friendly_name,
                    is_likely_device,
                    is_usb,
                    verified_fw: None,
                }
            })
            .collect();
        list.sort_by_key(|p| (!p.is_likely_device, !p.is_usb, p.path.clone()));
        list
    }

    pub fn quick_probe_ports(ports: &[PortEntry]) -> Vec<(String, String)> {
        let mut found = Vec::new();
        let Ok(frame) = protocol::build_frame(protocol::cmd::GET_INFO, &[]) else {
            return found;
        };
        let has_usb = ports.iter().any(|x| x.is_usb);
        for p in ports {
            if has_usb && !p.is_usb {
                continue;
            }
            let Ok(mut port) = serialport::new(&p.path, 115_200)
                .timeout(Duration::from_millis(120))
                .open()
            else {
                continue;
            };
            if port.write_all(&frame).is_err() || port.flush().is_err() {
                continue;
            }
            let mut parser = FrameParser::new();
            let mut buf = [0u8; 128];
            let deadline = std::time::Instant::now() + Duration::from_millis(180);
            let mut matched_fw: Option<String> = None;
            while std::time::Instant::now() < deadline && matched_fw.is_none() {
                match port.read(&mut buf) {
                    Ok(n) if n > 0 => {
                        parser.feed(&buf[..n], |f| {
                            if f.valid_crc && f.cmd == (protocol::cmd::GET_INFO | 0x80) {
                                if let Ok(info) = protocol::decode_info(&f.payload) {
                                    matched_fw = Some(info.fw_version);
                                }
                            }
                        });
                    }
                    Ok(_) => continue,
                    Err(ref e)
                        if e.kind() == std::io::ErrorKind::TimedOut
                            || e.kind() == std::io::ErrorKind::Interrupted =>
                    {
                        continue;
                    }
                    Err(_) => break,
                }
            }
            if let Some(fw) = matched_fw {
                found.push((p.path.clone(), fw));
            }
        }
        found
    }

    pub fn connect(&self, port_path: String, baud_rate: u32) -> Result<(), String> {
        self.disconnect();
        let port = serialport::new(&port_path, baud_rate)
            .timeout(Duration::from_millis(40))
            .open()
            .map_err(|e| format!("打开串口失败: {e}"))?;
        let mut reader = port
            .try_clone()
            .map_err(|e| format!("创建读取通道失败: {e}"))?;
        let writer = Arc::new(Mutex::new(port));
        let stop = Arc::new(AtomicBool::new(false));
        let stop_flag = stop.clone();
        let sink = self.sink.clone();
        let pending = self.pending.clone();
        let active_ref = self.active.clone();
        let path_for_thread = port_path.clone();

        let handle = thread::Builder::new()
            .name("ff-rx".into())
            .stack_size(128 * 1024)
            .spawn(move || {
                let mut parser = FrameParser::new();
                let mut buf = [0u8; 512];
                while !stop_flag.load(Ordering::Relaxed) {
                    match reader.read(&mut buf) {
                        Ok(0) => continue,
                        Ok(n) => {
                            let chunk = &buf[..n];
                            sink(SerialEvent::Raw(RawPacket {
                                dir: "RX",
                                cmd: chunk.get(2).copied(),
                                len: n,
                                hex: format_hex(chunk),
                                ts_ms: now_ms(),
                            }));
                            parser.feed(chunk, |frame| {
                                if !frame.valid_crc {
                                    sink(SerialEvent::Log(format!(
                                        "CRC 校验失败 (0x{:02X})",
                                        frame.cmd
                                    )));
                                    return;
                                }
                                let waiter = {
                                    let mut q = pending.lock().unwrap();
                                    q.iter()
                                        .position(|w| w.rcmd == frame.cmd)
                                        .and_then(|idx| q.remove(idx))
                                };
                                let is_live = frame.cmd == (protocol::cmd::GET_LIVE | 0x80)
                                    && frame.payload.len() >= 33;
                                if is_live {
                                    if let Ok(sample) = protocol::decode_live(&frame.payload) {
                                        sink(SerialEvent::Live(sample));
                                    }
                                }
                                if let Some(w) = waiter {
                                    let _ = w.tx.send(Ok(frame.payload));
                                }
                            });
                        }
                        Err(ref e)
                            if e.kind() == std::io::ErrorKind::TimedOut
                                || e.kind() == std::io::ErrorKind::Interrupted =>
                        {
                            continue;
                        }
                        Err(e) => {
                            sink(SerialEvent::Log(format!("串口断开: {e}")));
                            break;
                        }
                    }
                }
                let was_active = {
                    let mut guard = active_ref.lock().unwrap();
                    if guard.as_ref().is_some_and(|c| {
                        c.port_path == path_for_thread && Arc::ptr_eq(&c.stop, &stop_flag)
                    }) {
                        guard.take();
                        true
                    } else {
                        false
                    }
                };
                if was_active {
                    fail_all_pending(&pending, "串口已断开");
                    sink(SerialEvent::Status {
                        connected: false,
                        port: None,
                    });
                }
            })
            .map_err(|e| format!("启动串口线程失败: {e}"))?;

        *self.active.lock().unwrap() = Some(ActiveConn {
            port_path: port_path.clone(),
            writer,
            stop,
            handle: Some(handle),
        });
        (self.sink)(SerialEvent::Status {
            connected: true,
            port: Some(port_path),
        });
        Ok(())
    }

    pub fn disconnect(&self) {
        fail_all_pending(&self.pending, "连接已关闭");
        let conn = self.active.lock().unwrap().take();
        if let Some(mut c) = conn {
            c.stop.store(true, Ordering::Relaxed);
            if let Some(h) = c.handle.take() {
                let _ = h.join();
            }
            (self.sink)(SerialEvent::Status {
                connected: false,
                port: None,
            });
        }
    }

    pub fn send_command(
        &self,
        cmd: u8,
        payload: &[u8],
        timeout_ms: u64,
    ) -> Result<Vec<u8>, String> {
        let frame = protocol::build_frame(cmd, payload)?;
        let rcmd = cmd | 0x80;
        let writer = {
            let guard = self.active.lock().unwrap();
            guard
                .as_ref()
                .map(|c| c.writer.clone())
                .ok_or_else(|| "设备未连接".to_string())?
        };
        let (tx, rx) = mpsc::channel();
        self.pending
            .lock()
            .unwrap()
            .push_back(PendingCmd { rcmd, tx });
        (self.sink)(SerialEvent::Raw(RawPacket {
            dir: "TX",
            cmd: Some(cmd),
            len: frame.len(),
            hex: format_hex(&frame),
            ts_ms: now_ms(),
        }));
        {
            let mut port = writer.lock().map_err(|_| "串口锁异常".to_string())?;
            if let Err(e) = port.write_all(&frame).and_then(|_| port.flush()) {
                drop(port);
                remove_pending(&self.pending, rcmd);
                return Err(format!("串口写入失败: {e}"));
            }
        }
        match rx.recv_timeout(Duration::from_millis(timeout_ms)) {
            Ok(res) => res,
            Err(RecvTimeoutError::Timeout) => {
                remove_pending(&self.pending, rcmd);
                Err(format!("指令 0x{cmd:02X} 响应超时"))
            }
            Err(RecvTimeoutError::Disconnected) => Err("连接已中断".into()),
        }
    }
}

fn fail_all_pending(pending: &Arc<Mutex<VecDeque<PendingCmd>>>, msg: &str) {
    let mut q = pending.lock().unwrap();
    while let Some(w) = q.pop_front() {
        let _ = w.tx.send(Err(msg.to_string()));
    }
}

fn remove_pending(pending: &Arc<Mutex<VecDeque<PendingCmd>>>, rcmd: u8) {
    let mut q = pending.lock().unwrap();
    if let Some(idx) = q.iter().position(|w| w.rcmd == rcmd) {
        q.remove(idx);
    }
}
