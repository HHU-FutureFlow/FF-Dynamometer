use crate::protocol::{self, FrameParser, LiveSample};
use serde::Serialize;
use serialport::{SerialPort, SerialPortType};
use std::collections::VecDeque;
use std::io::{Read, Write};
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex};
use std::thread;
use std::time::{Duration, SystemTime, UNIX_EPOCH};
use tauri::{AppHandle, Emitter};
use tokio::sync::oneshot;

#[derive(Debug, Clone, Serialize)]
#[serde(rename_all = "camelCase")]
pub struct PortEntry {
    pub path: String,
    pub manufacturer: String,
    pub friendly_name: String,
    pub vendor_id: String,
    pub product_id: String,
    pub is_likely_device: bool,
}

#[derive(Debug, Clone, Serialize)]
#[serde(rename_all = "camelCase")]
pub struct ConnectionStatus {
    pub connected: bool,
    pub port_path: Option<String>,
}

#[derive(Debug, Clone, Serialize)]
pub struct RawPacketEvent {
    pub dir: &'static str,
    pub cmd: Option<u8>,
    pub len: usize,
    pub hex: String,
    pub ts: u64,
}

#[derive(Debug, Clone, Serialize)]
pub struct LogEvent {
    pub dir: &'static str,
    pub text: String,
}

struct PendingCmd {
    rcmd: u8,
    tx: oneshot::Sender<Result<Vec<u8>, String>>,
}

struct ActiveConn {
    port_path: String,
    writer: Arc<Mutex<Box<dyn SerialPort>>>,
    stop: Arc<AtomicBool>,
    handle: Option<thread::JoinHandle<()>>,
}

#[derive(Clone)]
pub struct SerialManager {
    app: AppHandle,
    active: Arc<Mutex<Option<ActiveConn>>>,
    pending: Arc<Mutex<VecDeque<PendingCmd>>>,
}

fn now_ms() -> u64 {
    SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .map(|d| d.as_millis() as u64)
        .unwrap_or(0)
}

fn format_hex(data: &[u8]) -> String {
    let mut out = String::with_capacity(data.len() * 3);
    for (i, b) in data.iter().enumerate() {
        if i > 0 {
            out.push(' ');
        }
        use std::fmt::Write;
        let _ = write!(&mut out, "{b:02X}");
    }
    out
}

impl SerialManager {
    pub fn new(app: AppHandle) -> Self {
        Self {
            app,
            active: Arc::new(Mutex::new(None)),
            pending: Arc::new(Mutex::new(VecDeque::new())),
        }
    }

    pub fn list_ports(&self) -> Vec<PortEntry> {
        let Ok(ports) = serialport::available_ports() else {
            return Vec::new();
        };
        ports
            .into_iter()
            .map(|p| {
                let (manufacturer, product, vid, pid) = match p.port_type {
                    SerialPortType::UsbPort(info) => (
                        info.manufacturer.unwrap_or_default(),
                        info.product.unwrap_or_default(),
                        format!("{:04x}", info.vid),
                        format!("{:04x}", info.pid),
                    ),
                    _ => (String::new(), String::new(), String::new(), String::new()),
                };
                let label_lc = format!("{manufacturer} {product}").to_lowercase();
                let is_likely_device = (vid == "0483" && pid == "5740")
                    || label_lc.contains("ff-powermeter")
                    || label_lc.contains("stm32");
                let friendly_name = if product.is_empty() {
                    p.port_name.clone()
                } else {
                    format!("{product} ({})", p.port_name)
                };
                PortEntry {
                    path: p.port_name,
                    manufacturer,
                    friendly_name,
                    vendor_id: vid,
                    product_id: pid,
                    is_likely_device,
                }
            })
            .collect()
    }

    pub fn connect(&self, port_path: String, baud_rate: u32) -> Result<ConnectionStatus, String> {
        self.disconnect();

        let port = serialport::new(&port_path, baud_rate)
            .timeout(Duration::from_millis(40))
            .open()
            .map_err(|e| format!("打开串口失败: {e}"))?;

        let mut reader = port
            .try_clone()
            .map_err(|e| format!("创建串口读取通道失败: {e}"))?;
        let writer = Arc::new(Mutex::new(port));
        let stop = Arc::new(AtomicBool::new(false));
        let stop_flag = stop.clone();
        let app = self.app.clone();
        let pending = self.pending.clone();
        let active_ref = self.active.clone();
        let path_for_thread = port_path.clone();

        let handle = thread::Builder::new()
            .name("ff-serial-rx".into())
            .spawn(move || {
                let mut parser = FrameParser::new();
                let mut buf = [0u8; 512];
                while !stop_flag.load(Ordering::Relaxed) {
                    match reader.read(&mut buf) {
                        Ok(0) => continue,
                        Ok(n) => {
                            let chunk = &buf[..n];
                            let _ = app.emit(
                                "serial:raw",
                                RawPacketEvent {
                                    dir: "RX",
                                    cmd: chunk.get(2).copied(),
                                    len: n,
                                    hex: format_hex(chunk),
                                    ts: now_ms(),
                                },
                            );
                            parser.feed(chunk, |frame| {
                                if !frame.valid_crc {
                                    let _ = app.emit(
                                        "serial:log",
                                        LogEvent {
                                            dir: "ERR",
                                            text: format!("CRC 校验失败 (0x{:02X})", frame.cmd),
                                        },
                                    );
                                    return;
                                }

                                let waiter = {
                                    let mut q = pending.lock().unwrap();
                                    q.iter()
                                        .position(|w| w.rcmd == frame.cmd)
                                        .and_then(|idx| q.remove(idx))
                                };

                                if let Some(w) = waiter {
                                    let is_live = frame.cmd == (protocol::cmd::GET_LIVE | 0x80)
                                        && frame.payload.len() >= 33;
                                    if is_live {
                                        if let Ok(sample) = protocol::decode_live(&frame.payload) {
                                            emit_live(&app, sample);
                                        }
                                    }
                                    let _ = w.tx.send(Ok(frame.payload));
                                    return;
                                }

                                if frame.cmd == (protocol::cmd::GET_LIVE | 0x80)
                                    && frame.payload.len() >= 33
                                {
                                    if let Ok(sample) = protocol::decode_live(&frame.payload) {
                                        emit_live(&app, sample);
                                    }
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
                            let _ = app.emit(
                                "serial:log",
                                LogEvent {
                                    dir: "ERR",
                                    text: format!("串口断开: {e}"),
                                },
                            );
                            break;
                        }
                    }
                }

                let was_active = {
                    let mut guard = active_ref.lock().unwrap();
                    if guard
                        .as_ref()
                        .is_some_and(|c| c.port_path == path_for_thread && Arc::ptr_eq(&c.stop, &stop_flag))
                    {
                        guard.take();
                        true
                    } else {
                        false
                    }
                };
                if was_active {
                    fail_all_pending(&pending, "串口已断开");
                    let _ = app.emit(
                        "serial:status",
                        ConnectionStatus {
                            connected: false,
                            port_path: None,
                        },
                    );
                }
            })
            .map_err(|e| format!("启动串口线程失败: {e}"))?;

        *self.active.lock().unwrap() = Some(ActiveConn {
            port_path: port_path.clone(),
            writer,
            stop,
            handle: Some(handle),
        });

        let status = ConnectionStatus {
            connected: true,
            port_path: Some(port_path),
        };
        let _ = self.app.emit("serial:status", status.clone());
        Ok(status)
    }

    pub fn disconnect(&self) {
        fail_all_pending(&self.pending, "连接已关闭");
        let conn = self.active.lock().unwrap().take();
        if let Some(mut c) = conn {
            c.stop.store(true, Ordering::Relaxed);
            if let Some(h) = c.handle.take() {
                let _ = h.join();
            }
            let _ = self.app.emit(
                "serial:status",
                ConnectionStatus {
                    connected: false,
                    port_path: None,
                },
            );
        }
    }

    pub async fn send_command(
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

        let (tx, rx) = oneshot::channel();
        self.pending.lock().unwrap().push_back(PendingCmd { rcmd, tx });

        let _ = self.app.emit(
            "serial:raw",
            RawPacketEvent {
                dir: "TX",
                cmd: Some(cmd),
                len: frame.len(),
                hex: format_hex(&frame),
                ts: now_ms(),
            },
        );

        let write_res = tokio::task::spawn_blocking(move || {
            let mut port = writer.lock().map_err(|_| "串口锁异常".to_string())?;
            port.write_all(&frame)
                .map_err(|e| format!("串口写入失败: {e}"))?;
            port.flush().map_err(|e| format!("串口刷新失败: {e}"))?;
            Ok::<(), String>(())
        })
        .await
        .map_err(|e| format!("写入任务异常: {e}"))?;

        if let Err(err) = write_res {
            remove_pending(&self.pending, rcmd);
            return Err(err);
        }

        match tokio::time::timeout(Duration::from_millis(timeout_ms), rx).await {
            Ok(Ok(res)) => res,
            Ok(Err(_)) => Err("连接已中断".into()),
            Err(_) => {
                remove_pending(&self.pending, rcmd);
                Err(format!("指令 0x{cmd:02X} 响应超时"))
            }
        }
    }
}

fn emit_live(app: &AppHandle, sample: LiveSample) {
    let _ = app.emit("serial:live", sample);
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
