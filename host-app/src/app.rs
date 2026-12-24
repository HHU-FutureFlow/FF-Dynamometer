use crate::gfx::{Rect, Spring};
use crate::ota::{self, FirmwareCheckResult, FirmwareFileMeta};
use crate::protocol::{self, DeviceConfig, DeviceInfo, LiveSample, LogInfo, LogRecord};
use crate::serial::{PortEntry, SerialEvent, SerialManager};
use crate::updater::{self, AppSettings, HostUpdateCheckResult};
use std::collections::VecDeque;
use std::path::PathBuf;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex};
use std::thread;
use std::time::{Instant, SystemTime, UNIX_EPOCH};
use windows::core::PCWSTR;
use windows::Win32::Foundation::{HANDLE, HGLOBAL, HWND, LPARAM, WPARAM};
use windows::Win32::Graphics::Dwm::{DwmSetWindowAttribute, DWMWA_USE_IMMERSIVE_DARK_MODE, DWMWA_WINDOW_CORNER_PREFERENCE, DWMWCP_ROUND};
use windows::Win32::System::Com::{
    CoCreateInstance, CoInitializeEx, CoTaskMemFree, CoUninitialize, CLSCTX_INPROC_SERVER,
    COINIT_APARTMENTTHREADED,
};
use windows::Win32::System::DataExchange::{CloseClipboard, GetClipboardData, OpenClipboard};
use windows::Win32::System::Memory::{GlobalLock, GlobalUnlock};
use windows::Win32::UI::Shell::Common::COMDLG_FILTERSPEC;
use windows::Win32::UI::Shell::{
    FileOpenDialog, FileSaveDialog, IFileOpenDialog, IFileSaveDialog, ShellExecuteW,
    FOS_FILEMUSTEXIST, FOS_OVERWRITEPROMPT, SIGDN_FILESYSPATH,
};
use windows::Win32::UI::WindowsAndMessaging::{PostMessageW, SW_SHOWNORMAL, WM_APP};

pub const WM_APP_EVENT: u32 = WM_APP + 1;
const CF_UNICODETEXT: u32 = 13;

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub enum ViewId {
    Live = 0,
    Logs = 1,
    Config = 2,
    Ota = 3,
    Console = 4,
}

impl ViewId {
    pub const ALL: [ViewId; 5] = [
        ViewId::Live,
        ViewId::Logs,
        ViewId::Config,
        ViewId::Ota,
        ViewId::Console,
    ];
    pub fn label(self) -> &'static str {
        match self {
            ViewId::Live => "实时监控",
            ViewId::Logs => "历史记录",
            ViewId::Config => "设备配置",
            ViewId::Ota => "固件与更新",
            ViewId::Console => "协议终端",
        }
    }
}

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub enum FieldId {
    LogStart,
    LogLimit,
    LogSearch,
    CfgShunt,
    CfgVg,
    CfgVo,
    CfgIg,
    CfgIo,
    CfgOvp,
    CfgUvp,
    CfgOcp,
    CfgOpp,
    CfgOtp,
    CfgVpMin,
    CfgVpMax,
    OtaVersion,
    UpdBaseUrl,
    ManualHex,
}

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub enum Action {
    WinMin,
    WinMax,
    WinClose,
    ToggleTheme,
    Nav(ViewId),
    PortDropdown,
    SelectPort(usize),
    RefreshPorts,
    ToggleConnect,
    CloseConnectModal,
    ConnectFromModal,
    QuickScanPorts,
    ModalNoop,
    ToggleStream,
    EnergyReset,
    ToggleCh(u8), // 0=U 1=I 2=P 3=T
    SetWindow(usize),
    ToggleSmooth,
    ToggleChartPause,
    ClearLive,
    ExportLiveCsv,
    LogInfo,
    LogDownload,
    LogClearOpen,
    LogClearConfirm,
    LogClearCancel,
    LogExportCsv,
    LogExportJson,
    CfgRead,
    CfgDefaults,
    CfgSave,
    CfgToggleRot,
    CfgToggleInv,
    CfgToggleBgr,
    CfgToggleBootAnim,
    CfgSetBootHold(u8),
    CfgToggleUiAnimMaster,
    CfgToggleUiWipe,
    CfgToggleUiPips,
    CfgToggleUiChrome,
    CfgToggleUiBars,
    CfgToggleUiSlide,
    CfgToggleUiList,
    CfgToggleUiToast,
    CfgSetAnimSpeed(u8),
    CfgToggleBuzzerMaster,
    CfgToggleBuzzerFlag(u8),
    CfgSetBuzzerSound(u8),
    CfgSetBuzzerVolume(u8),
    BuzzerTest,
    OtaPane(u8), // 0=fw 1=app
    FwCheck,
    FwDownload,
    FwNotes,
    OtaPick,
    OtaStart,
    AppCheck,
    AppAction,
    AppNotes,
    ToggleAutoCheck,
    UpdSave,
    UpdReset,
    JumpToUpdate,
    DismissUpdatePopup,
    ToggleHideStream,
    ConsoleClear,
    ManualCmdPrev,
    ManualCmdNext,
    ManualSend,
    FocusField(FieldId),
}

#[derive(Clone)]
pub struct Hit {
    pub rect: Rect,
    pub action: Action,
    pub key: u32,
}

#[derive(Clone)]
pub struct ChartPt {
    pub t_s: f32,
    pub u: f32,
    pub i: f32,
    pub p: f32,
    pub t: f32,
}

#[derive(Clone)]
pub struct Toast {
    pub msg: String,
    pub tone: u8, // 0=info 1=ok 2=err
    pub created: Instant,
    pub slide: Spring,
}

pub enum BgEvent {
    Serial(SerialEvent),
    Info(Result<DeviceInfo, String>),
    Config(Result<DeviceConfig, String>, bool),
    ConfigSaved(Result<(), String>),
    LogInfo(Result<LogInfo, String>),
    LogProgress(usize, usize, u8),
    LogsDone(Result<Vec<LogRecord>, String>),
    LogsCleared(Result<(), String>),
    EnergyReset(Result<(), String>),
    StreamSet(Result<bool, String>),
    ManualResult(Result<(u8, u8, String), String>),
    OtaProgress(u8, u8, u64, String, u64),
    OtaDone(Result<(usize, String), String>),
    OtaReconnectFound { port: String, fw_version: String },
    OtaReconnectTimeout,
    FwCheck(Result<FirmwareCheckResult, String>, bool),
    FwDlProgress(u8),
    FwDlDone(Result<FirmwareFileMeta, String>),
    AppCheck(Result<HostUpdateCheckResult, String>, bool),
    AppDlProgress(u8, String),
    AppDlDone(Result<PathBuf, String>),
    ScanDone(Vec<(String, String)>),
}

#[derive(Default)]
pub struct LiveStats {
    pub has: bool,
    pub v_min: f32,
    pub v_max: f32,
    pub i_max: f32,
    pub p_max: f32,
    pub t_max: f32,
    pub p_sum: f64,
    pub cnt: u64,
}

impl LiveStats {
    pub fn new() -> Self {
        Self {
            v_min: f32::INFINITY,
            t_max: f32::NEG_INFINITY,
            ..Default::default()
        }
    }
    pub fn push(&mut self, u: f32, i: f32, p: f32, t: f32) {
        self.has = true;
        if u < self.v_min { self.v_min = u; }
        if u > self.v_max { self.v_max = u; }
        if i.abs() > self.i_max { self.i_max = i.abs(); }
        if p.abs() > self.p_max { self.p_max = p.abs(); }
        if t > self.t_max { self.t_max = t; }
        self.p_sum += p.abs() as f64;
        self.cnt += 1;
    }
}

pub const MANUAL_CMDS: &[(u8, &str)] = &[
    (0x01, "0x01 设备信息"),
    (0x02, "0x02 实时采样"),
    (0x03, "0x03 开关推流"),
    (0x10, "0x10 日志信息"),
    (0x20, "0x20 读取配置"),
    (0x22, "0x22 清零统计"),
    (0x23, "0x23 蜂鸣器试听"),
];

pub struct App {
    pub hwnd: HWND,
    pub settings: AppSettings,
    pub dark: bool,
    pub serial: SerialManager,
    pub queue: Arc<Mutex<VecDeque<BgEvent>>>,
    pub event_pending: Arc<AtomicBool>,

    // Navigation & animation state
    pub view: ViewId,
    pub nav_spring: Spring,
    pub view_enter: Spring,
    pub view_dir: f32,
    pub ota_pane: u8,
    pub ota_seg: Spring,
    pub modal_clear: bool,
    pub modal_spring: Spring,
    pub connect_modal: bool,
    pub connect_modal_spring: Spring,
    pub port_menu_open: bool,
    pub port_menu_spring: Spring,
    pub hover_key: u32,
    pub pressed_key: u32,
    pub cursor_x: f32,
    pub cursor_y: f32,
    pub last_tick: Instant,
    pub pulse_phase: f32,
    pub toast_list: Vec<Toast>,
    pub hits: Vec<Hit>,
    pub scope_rect: Rect,
    pub hist_rect: Rect,
    pub fw_notes_rect: Rect,
    pub fw_notes_scroll: f32,
    pub fw_notes_content_h: f32,
    pub fw_notes_cache: Vec<crate::richtext::Block>,
    pub host_notes_rect: Rect,
    pub host_notes_scroll: f32,
    pub host_notes_content_h: f32,
    pub host_notes_cache: Vec<crate::richtext::Block>,
    pub bl_slider_rect: Rect,
    pub dragging_bl: bool,

    // Toggle springs
    pub tgl_rot: Spring,
    pub tgl_inv: Spring,
    pub tgl_bgr: Spring,
    pub tgl_boot: Spring,
    pub tgl_ui_anim: Spring,
    pub tgl_ui_wipe: Spring,
    pub tgl_ui_pips: Spring,
    pub tgl_ui_chrome: Spring,
    pub tgl_ui_bars: Spring,
    pub tgl_ui_slide: Spring,
    pub tgl_ui_list: Spring,
    pub tgl_ui_toast: Spring,
    pub tgl_buz: Spring,
    pub tgl_buz_ov: Spring,
    pub tgl_buz_uv: Spring,
    pub tgl_buz_oc: Spring,
    pub tgl_buz_op: Spring,
    pub tgl_buz_ot: Spring,
    pub tgl_buz_err: Spring,
    pub tgl_auto: Spring,
    pub tgl_hide: Spring,
    pub tgl_smooth: Spring,

    // Live Y-axis spring auto-range
    pub y_min_s: Spring,
    pub y_max_s: Spring,

    // Serial / device state
    pub ports: Vec<PortEntry>,
    pub selected_port: usize,
    pub scanning_ports: bool,
    pub scan_status: String,
    pub connected: bool,
    pub port_label: String,
    pub stream_on: bool,
    pub device_info: Option<DeviceInfo>,
    pub latest_live: Option<LiveSample>,
    pub mirror_hold_sample: Option<LiveSample>,
    pub wave_fast_points: VecDeque<ChartPt>,
    pub wave_slow_points: VecDeque<ChartPt>,
    pub wave_slow_div: u8,
    pub last_toast_code: u8,
    pub live_points: VecDeque<ChartPt>,
    pub spark_u: VecDeque<f32>,
    pub spark_i: VecDeque<f32>,
    pub spark_p: VecDeque<f32>,
    pub stats: LiveStats,
    pub ch_on: [bool; 4], // U, I, P, T
    pub chart_window: usize,
    pub chart_smooth: bool,
    pub chart_paused: bool,

    // Logs state
    pub log_info: Option<LogInfo>,
    pub hist_records: Vec<LogRecord>,
    pub log_scroll: f32,
    pub log_progress: Option<(usize, usize, u8)>,
    pub log_status: String,
    pub hist_zoom: f32,
    pub hist_pan: f32,
    pub hist_dragging: bool,
    pub hist_drag_x: f32,
    pub hist_drag_pan0: f32,

    // Config state
    pub cfg: DeviceConfig,
    pub cfg_dirty: bool,
    pub cfg_status: (String, u8),

    // OTA & Updater state
    pub ota_file: Option<FirmwareFileMeta>,
    pub ota_stage: i8, // -1 idle, 0..3
    pub ota_pct: u8,
    pub ota_speed: u64,
    pub ota_hint: String,
    pub ota_busy: bool,
    pub ota_reconnecting: bool,
    pub ota_reconnect_cancel: Arc<AtomicBool>,
    pub ota_logs: Vec<String>,
    pub fw_check: Option<FirmwareCheckResult>,
    pub fw_status: String,
    pub fw_dl_pct: Option<u8>,
    pub host_check: Option<HostUpdateCheckResult>,
    pub host_status: String,
    pub host_dl_pct: Option<u8>,
    pub host_staged: Option<PathBuf>,
    pub host_busy: bool,
    pub upd_status: (String, u8),
    pub update_popup_open: bool,
    pub update_popup_spring: Spring,
    pub update_popup_pane: u8,
    pub update_popup_title: String,
    pub update_popup_desc: String,

    // Console state
    pub raw_lines: VecDeque<String>,
    pub hide_stream: bool,
    pub manual_cmd_idx: usize,

    // Editable fields
    pub active_field: Option<FieldId>,
    pub caret_blink: f32,
    pub fields: Vec<(FieldId, String)>,
}

impl App {
    pub fn new(hwnd: HWND, settings: AppSettings) -> Self {
        let dark = settings.dark_mode.unwrap_or_else(system_prefers_dark);
        let queue: Arc<Mutex<VecDeque<BgEvent>>> = Arc::new(Mutex::new(VecDeque::new()));
        let event_pending = Arc::new(AtomicBool::new(false));
        let q_clone = queue.clone();
        let ep_clone = event_pending.clone();
        let hwnd_raw = hwnd.0 as isize;
        let serial = SerialManager::new(Arc::new(move |ev| {
            let should_post = {
                q_clone.lock().unwrap().push_back(BgEvent::Serial(ev));
                !ep_clone.swap(true, Ordering::AcqRel)
            };
            if should_post {
                unsafe {
                    let _ = PostMessageW(Some(HWND(hwnd_raw as *mut _)), WM_APP_EVENT, WPARAM(0), LPARAM(0));
                }
            }
        }));

        let cfg = default_config();
        let auto_on = settings.auto_check_updates;
        let base_url = settings.update_base_url.clone();
        let mut app = Self {
            hwnd,
            settings,
            dark,
            serial,
            queue,
            event_pending,
            view: ViewId::Live,
            nav_spring: Spring::new(0.0, 260.0, 22.0),
            view_enter: Spring::new(1.0, 220.0, 22.0),
            view_dir: 1.0,
            ota_pane: 0,
            ota_seg: Spring::new(0.0, 280.0, 24.0),
            modal_clear: false,
            modal_spring: Spring::new(0.0, 300.0, 26.0),
            connect_modal: true,
            connect_modal_spring: Spring::new(0.0, 260.0, 22.0),
            port_menu_open: false,
            port_menu_spring: Spring::new(0.0, 320.0, 28.0),
            hover_key: 0,
            pressed_key: 0,
            cursor_x: -1.0,
            cursor_y: -1.0,
            last_tick: Instant::now(),
            pulse_phase: 0.0,
            toast_list: Vec::new(),
            hits: Vec::new(),
            scope_rect: Rect::default(),
            hist_rect: Rect::default(),
            fw_notes_rect: Rect::default(),
            fw_notes_scroll: 0.0,
            fw_notes_content_h: 0.0,
            fw_notes_cache: Vec::new(),
            host_notes_rect: Rect::default(),
            host_notes_scroll: 0.0,
            host_notes_content_h: 0.0,
            host_notes_cache: Vec::new(),
            bl_slider_rect: Rect::default(),
            dragging_bl: false,
            tgl_rot: Spring::new(0.0, 340.0, 26.0),
            tgl_inv: Spring::new(1.0, 340.0, 26.0),
            tgl_bgr: Spring::new(0.0, 340.0, 26.0),
            tgl_boot: Spring::new(1.0, 340.0, 26.0),
            tgl_ui_anim: Spring::new(1.0, 340.0, 26.0),
            tgl_ui_wipe: Spring::new(1.0, 340.0, 26.0),
            tgl_ui_pips: Spring::new(1.0, 340.0, 26.0),
            tgl_ui_chrome: Spring::new(1.0, 340.0, 26.0),
            tgl_ui_bars: Spring::new(1.0, 340.0, 26.0),
            tgl_ui_slide: Spring::new(1.0, 340.0, 26.0),
            tgl_ui_list: Spring::new(1.0, 340.0, 26.0),
            tgl_ui_toast: Spring::new(1.0, 340.0, 26.0),
            tgl_buz: Spring::new(1.0, 340.0, 26.0),
            tgl_buz_ov: Spring::new(1.0, 340.0, 26.0),
            tgl_buz_uv: Spring::new(1.0, 340.0, 26.0),
            tgl_buz_oc: Spring::new(1.0, 340.0, 26.0),
            tgl_buz_op: Spring::new(1.0, 340.0, 26.0),
            tgl_buz_ot: Spring::new(1.0, 340.0, 26.0),
            tgl_buz_err: Spring::new(1.0, 340.0, 26.0),
            tgl_auto: Spring::new(if auto_on { 1.0 } else { 0.0 }, 340.0, 26.0),
            tgl_hide: Spring::new(1.0, 340.0, 26.0),
            tgl_smooth: Spring::new(1.0, 340.0, 26.0),
            y_min_s: Spring::new(0.0, 120.0, 18.0),
            y_max_s: Spring::new(30.0, 120.0, 18.0),
            ports: Vec::new(),
            selected_port: 0,
            scanning_ports: false,
            scan_status: String::new(),
            connected: false,
            port_label: String::new(),
            stream_on: true,
            device_info: None,
            latest_live: None,
            mirror_hold_sample: None,
            wave_fast_points: VecDeque::with_capacity(124),
            wave_slow_points: VecDeque::with_capacity(124),
            wave_slow_div: 0,
            last_toast_code: 0,
            live_points: VecDeque::with_capacity(620),
            spark_u: VecDeque::with_capacity(64),
            spark_i: VecDeque::with_capacity(64),
            spark_p: VecDeque::with_capacity(64),
            stats: LiveStats::new(),
            ch_on: [true, true, true, false],
            chart_window: 300,
            chart_smooth: true,
            chart_paused: false,
            log_info: None,
            hist_records: Vec::new(),
            log_scroll: 0.0,
            log_progress: None,
            log_status: String::new(),
            hist_zoom: 1.0,
            hist_pan: 0.0,
            hist_dragging: false,
            hist_drag_x: 0.0,
            hist_drag_pan0: 0.0,
            cfg,
            cfg_dirty: false,
            cfg_status: (String::new(), 0),
            ota_file: None,
            ota_stage: -1,
            ota_pct: 0,
            ota_speed: 0,
            ota_hint: "支持拖入或选择 .bin 固件文件".into(),
            ota_busy: false,
            ota_reconnecting: false,
            ota_reconnect_cancel: Arc::new(AtomicBool::new(false)),
            ota_logs: Vec::new(),
            fw_check: None,
            fw_status: "点击检查远端固件版本".into(),
            fw_dl_pct: None,
            host_check: None,
            host_status: "使用增量补丁更新，无需安装包".into(),
            host_dl_pct: None,
            host_staged: None,
            host_busy: false,
            upd_status: (String::new(), 0),
            update_popup_open: false,
            update_popup_spring: Spring::new(0.0, 290.0, 24.0),
            update_popup_pane: 1,
            update_popup_title: String::new(),
            update_popup_desc: String::new(),
            raw_lines: VecDeque::with_capacity(220),
            hide_stream: true,
            manual_cmd_idx: 0,
            active_field: None,
            caret_blink: 0.0,
            fields: vec![
                (FieldId::LogStart, "0".into()),
                (FieldId::LogLimit, "300".into()),
                (FieldId::LogSearch, String::new()),
                (FieldId::CfgShunt, "500".into()),
                (FieldId::CfgVg, "1000000".into()),
                (FieldId::CfgVo, "0".into()),
                (FieldId::CfgIg, "1000000".into()),
                (FieldId::CfgIo, "0".into()),
                (FieldId::CfgOvp, "34.0".into()),
                (FieldId::CfgUvp, "0.0".into()),
                (FieldId::CfgOcp, "30.0".into()),
                (FieldId::CfgOpp, "1000.0".into()),
                (FieldId::CfgOtp, "60.0".into()),
                (FieldId::CfgVpMin, "10.0".into()),
                (FieldId::CfgVpMax, "29.2".into()),
                (FieldId::OtaVersion, String::new()),
                (FieldId::UpdBaseUrl, base_url),
                (FieldId::ManualHex, String::new()),
            ],
        };
        app.connect_modal_spring.target = 1.0;
        app.apply_dwm_chrome();
        app.refresh_ports();
        app.trigger_quick_scan();
        if app.settings.auto_check_updates {
            app.trigger_startup_update_check();
        }
        app
    }

    pub fn trigger_startup_update_check(&self) {
        let base = self.settings.update_base_url.clone();
        self.spawn_bg(move |q, ep, h| {
            // Let initial window frame and port quick scan complete first.
            thread::sleep(std::time::Duration::from_millis(1200));
            let r = updater::check_host_update(&base);
            push_ev(&q, &ep, h, BgEvent::AppCheck(r, true));
        });
    }

    pub fn field(&self, id: FieldId) -> &str {
        self.fields
            .iter()
            .find(|(k, _)| *k == id)
            .map(|(_, v)| v.as_str())
            .unwrap_or("")
    }

    pub fn field_mut(&mut self, id: FieldId) -> &mut String {
        if let Some(pos) = self.fields.iter().position(|(k, _)| *k == id) {
            return &mut self.fields[pos].1;
        }
        self.fields.push((id, String::new()));
        &mut self.fields.last_mut().unwrap().1
    }

    fn spawn_bg<F: FnOnce(Arc<Mutex<VecDeque<BgEvent>>>, Arc<AtomicBool>, HWND) + Send + 'static>(&self, f: F) {
        let q = self.queue.clone();
        let ep = self.event_pending.clone();
        let hwnd_raw = self.hwnd.0 as isize;
        let _ = thread::Builder::new().stack_size(256 * 1024).spawn(move || {
            f(q, ep, HWND(hwnd_raw as *mut _));
        });
    }

    pub fn push_toast(&mut self, msg: impl Into<String>, tone: u8) {
        self.toast_list.push(Toast {
            msg: msg.into(),
            tone,
            created: Instant::now(),
            slide: Spring::new(0.0, 290.0, 22.0),
        });
        self.toast_list.last_mut().unwrap().slide.target = 1.0;
        if self.toast_list.len() > 4 {
            self.toast_list.remove(0);
        }
    }

    pub fn apply_dwm_chrome(&self) {
        apply_dwm_chrome_hwnd(self.hwnd, self.dark);
    }

    pub fn refresh_ports(&mut self) {
        let prev = self.ports.get(self.selected_port).map(|p| p.path.clone());
        let old_verified: Vec<(String, String)> = self
            .ports
            .iter()
            .filter_map(|p| p.verified_fw.clone().map(|fw| (p.path.clone(), fw)))
            .collect();
        self.ports = self.serial.list_ports();
        for (path, fw) in old_verified {
            if let Some(p) = self.ports.iter_mut().find(|x| x.path == path) {
                p.verified_fw = Some(fw);
            }
        }
        self.ports.sort_by_key(|p| (p.verified_fw.is_none(), !p.is_likely_device, !p.is_usb, p.path.clone()));
        if let Some(best) = self.ports.iter().position(|p| p.verified_fw.is_some() || p.is_likely_device) {
            self.selected_port = best;
            return;
        }
        if let Some(prev_path) = prev {
            if let Some(i) = self.ports.iter().position(|p| p.path == prev_path) {
                self.selected_port = i;
                return;
            }
        }
        self.selected_port = 0;
    }

    pub fn trigger_quick_scan(&mut self) {
        if self.connected || self.scanning_ports {
            return;
        }
        self.refresh_ports();
        if self.ports.is_empty() {
            self.scan_status = "未检测到串口".into();
            return;
        }
        self.scanning_ports = true;
        self.scan_status.clear();
        let snap = self.ports.clone();
        self.spawn_bg(move |q, ep, h| {
            let found = SerialManager::quick_probe_ports(&snap);
            push_ev(&q, &ep, h, BgEvent::ScanDone(found));
        });
    }

    pub fn timer_interval_ms(&self) -> Option<u32> {
        let fast = self.nav_spring.active()
            || self.view_enter.active()
            || self.ota_seg.active()
            || self.modal_spring.active()
            || self.connect_modal_spring.active()
            || self.port_menu_spring.active()
            || self.update_popup_spring.active()
            || self.tgl_rot.active()
            || self.tgl_inv.active()
            || self.tgl_bgr.active()
            || self.tgl_boot.active()
            || self.tgl_ui_anim.active()
            || self.tgl_ui_wipe.active()
            || self.tgl_ui_pips.active()
            || self.tgl_ui_chrome.active()
            || self.tgl_ui_bars.active()
            || self.tgl_ui_slide.active()
            || self.tgl_ui_list.active()
            || self.tgl_ui_toast.active()
            || self.tgl_buz.active()
            || self.tgl_buz_ov.active()
            || self.tgl_buz_uv.active()
            || self.tgl_buz_oc.active()
            || self.tgl_buz_op.active()
            || self.tgl_buz_ot.active()
            || self.tgl_buz_err.active()
            || self.tgl_auto.active()
            || self.tgl_hide.active()
            || self.tgl_smooth.active()
            || self.y_min_s.active()
            || self.y_max_s.active()
            || !self.toast_list.is_empty()
            || self.active_field.is_some()
            || (self.connected && self.view == ViewId::Live && !self.chart_paused)
            || self.host_busy
            || self.scanning_ports;
        if fast {
            Some(16)
        } else if self.connected || self.ota_busy {
            // Only the subtle titlebar pulse dot animates on non-Live pages.
            Some(120)
        } else {
            None
        }
    }

    #[allow(dead_code)]
    pub fn needs_animation(&self) -> bool {
        self.timer_interval_ms().is_some()
    }

    pub fn step_animations(&mut self) -> bool {
        let now = Instant::now();
        let dt = now.duration_since(self.last_tick).as_secs_f32().clamp(0.001, 0.05);
        self.last_tick = now;
        if self.connected {
            self.pulse_phase = (self.pulse_phase + dt * 3.0) % std::f32::consts::TAU;
        }
        if self.active_field.is_some() {
            self.caret_blink = (self.caret_blink + dt) % 1.0;
        }
        let mut active = self.connected || self.active_field.is_some();
        active |= self.nav_spring.step(dt);
        active |= self.view_enter.step(dt);
        active |= self.ota_seg.step(dt);
        active |= self.modal_spring.step(dt);
        active |= self.connect_modal_spring.step(dt);
        active |= self.port_menu_spring.step(dt);
        active |= self.update_popup_spring.step(dt);
        active |= self.tgl_rot.step(dt);
        active |= self.tgl_inv.step(dt);
        active |= self.tgl_bgr.step(dt);
        active |= self.tgl_boot.step(dt);
        active |= self.tgl_ui_anim.step(dt);
        active |= self.tgl_ui_wipe.step(dt);
        active |= self.tgl_ui_pips.step(dt);
        active |= self.tgl_ui_chrome.step(dt);
        active |= self.tgl_ui_bars.step(dt);
        active |= self.tgl_ui_slide.step(dt);
        active |= self.tgl_ui_list.step(dt);
        active |= self.tgl_ui_toast.step(dt);
        active |= self.tgl_buz.step(dt);
        active |= self.tgl_buz_ov.step(dt);
        active |= self.tgl_buz_uv.step(dt);
        active |= self.tgl_buz_oc.step(dt);
        active |= self.tgl_buz_op.step(dt);
        active |= self.tgl_buz_ot.step(dt);
        active |= self.tgl_buz_err.step(dt);
        active |= self.tgl_auto.step(dt);
        active |= self.tgl_hide.step(dt);
        active |= self.tgl_smooth.step(dt);
        active |= self.y_min_s.step(dt);
        active |= self.y_max_s.step(dt);
        for t in &mut self.toast_list {
            let age = now.duration_since(t.created).as_secs_f32();
            if age > 2.8 {
                t.slide.target = 0.0;
            }
            active |= t.slide.step(dt);
        }
        self.toast_list.retain(|t| {
            let age = now.duration_since(t.created).as_secs_f32();
            age < 3.4 && (t.slide.target > 0.5 || t.slide.value > 0.02)
        });
        active || !self.toast_list.is_empty()
    }

    pub fn drain_events(&mut self) -> bool {
        let drained: Vec<BgEvent> = {
            let mut q = self.queue.lock().unwrap();
            self.event_pending.store(false, Ordering::Release);
            q.drain(..).collect()
        };
        let mut need_paint = false;
        for ev in drained {
            match ev {
                BgEvent::Serial(se) => match se {
                    SerialEvent::Status { connected, port } => {
                        self.connected = connected;
                        self.port_label = port.unwrap_or_default();
                        if !connected {
                            self.device_info = None;
                            self.mirror_hold_sample = None;
                            self.wave_fast_points.clear();
                            self.wave_slow_points.clear();
                            self.wave_slow_div = 0;
                            self.last_toast_code = 0;
                            if self.cfg_status.1 == 2 && self.cfg_status.0.contains("版本") {
                                self.cfg_status = (String::new(), 0);
                            }
                        }
                        need_paint = true;
                    }
                    SerialEvent::Live(s) => {
                        self.on_live(s);
                        if self.view == ViewId::Live {
                            need_paint = true;
                        }
                    }
                    SerialEvent::Raw(pkt) => {
                        if self.hide_stream && pkt.cmd == Some(0x82) {
                            continue;
                        }
                        let sec = (pkt.ts_ms / 1000) % 86400;
                        let h = sec / 3600;
                        let m = (sec % 3600) / 60;
                        let sc = sec % 60;
                        self.raw_lines.push_back(format!(
                            "[{h:02}:{m:02}:{sc:02}] {} ({}B) {}",
                            pkt.dir, pkt.len, pkt.hex
                        ));
                        while self.raw_lines.len() > 200 {
                            self.raw_lines.pop_front();
                        }
                        if self.view == ViewId::Console {
                            need_paint = true;
                        }
                    }
                    SerialEvent::Log(msg) => {
                        self.push_toast(msg, 2);
                        need_paint = true;
                    }
                },
                BgEvent::Info(Ok(info)) => {
                    self.device_info = Some(info);
                    if let Err(msg) = self.cfg_version_check() {
                        self.cfg_status = (self.cfg_version_status_label(), 2);
                        self.push_toast(msg, 2);
                    } else if self.cfg_status.1 == 2 && self.cfg_status.0.contains("版本") {
                        self.cfg_status = (String::new(), 0);
                    }
                    need_paint = true;
                }
                BgEvent::Info(Err(e)) => { self.push_toast(e, 2); need_paint = true; }
                BgEvent::Config(Ok(cfg), notify) => {
                    self.apply_cfg(cfg, false);
                    if !self.can_edit_cfg() {
                        self.cfg_status = (self.cfg_version_status_label(), 2);
                    } else if notify {
                        self.cfg_status = ("已读取".into(), 1);
                    }
                    need_paint = true;
                }
                BgEvent::Config(Err(e), _) => { self.cfg_status = (e, 2); need_paint = true; }
                BgEvent::ConfigSaved(Ok(())) => {
                    self.cfg_dirty = false;
                    self.cfg_status = ("已保存".into(), 1);
                    self.push_toast("配置已保存", 1);
                    let ser = self.serial.clone();
                    self.spawn_bg(move |q, ep, h| {
                        let r = ser
                            .send_command(protocol::cmd::CFG_GET, &[], 1500)
                            .and_then(|pl| protocol::decode_config(&pl));
                        push_ev(&q, &ep, h, BgEvent::Config(r, false));
                    });
                    need_paint = true;
                }
                BgEvent::ConfigSaved(Err(e)) => { self.cfg_status = (e, 2); need_paint = true; }
                BgEvent::LogInfo(Ok(info)) => {
                    *self.field_mut(FieldId::LogStart) = info.oldest_seq.to_string();
                    self.log_info = Some(info);
                    need_paint = true;
                }
                BgEvent::LogInfo(Err(e)) => { self.push_toast(e, 2); need_paint = true; }
                BgEvent::LogProgress(loaded, total, pct) => {
                    self.log_progress = Some((loaded, total, pct));
                    self.log_status = format!("读取中 {pct}% ({loaded}/{total})");
                    need_paint = true;
                }
                BgEvent::LogsDone(Ok(recs)) => {
                    let n = recs.len();
                    self.hist_records = recs;
                    self.log_scroll = 0.0;
                    self.hist_zoom = 1.0;
                    self.hist_pan = 0.0;
                    self.log_progress = None;
                    self.log_status = format!("已加载 {n} 条");
                    need_paint = true;
                }
                BgEvent::LogsDone(Err(e)) => {
                    self.log_progress = None;
                    self.log_status = e.clone();
                    self.push_toast(e, 2);
                    need_paint = true;
                }
                BgEvent::LogsCleared(Ok(())) => {
                    self.hist_records.clear();
                    self.log_status = "已清空".into();
                    self.push_toast("历史记录已清空", 1);
                    self.trigger_log_info();
                    need_paint = true;
                }
                BgEvent::LogsCleared(Err(e)) => {
                    self.log_status = e.clone();
                    self.push_toast(e, 2);
                    need_paint = true;
                }
                BgEvent::EnergyReset(Ok(())) => {
                    self.stats = LiveStats::new();
                    self.wave_fast_points.clear();
                    self.wave_slow_points.clear();
                    self.wave_slow_div = 0;
                    self.push_toast("已清零统计", 1);
                    need_paint = true;
                }
                BgEvent::EnergyReset(Err(e)) => { self.push_toast(e, 2); need_paint = true; }
                BgEvent::StreamSet(Ok(en)) => { self.stream_on = en; need_paint = true; }
                BgEvent::StreamSet(Err(e)) => { self.push_toast(e, 2); need_paint = true; }
                BgEvent::ManualResult(Ok((cmd, _code, msg))) => {
                    self.push_toast(format!("0x{cmd:02X} → {msg}"), 1);
                    need_paint = true;
                }
                BgEvent::ManualResult(Err(e)) => { self.push_toast(e, 2); need_paint = true; }
                BgEvent::OtaProgress(stage, pct, speed, msg, ts_sec) => {
                    self.ota_stage = stage as i8;
                    self.ota_pct = pct;
                    self.ota_speed = speed;
                    self.ota_hint = msg.clone();
                    self.append_ota_log_at(ts_sec, msg);
                    if self.view == ViewId::Ota {
                        need_paint = true;
                    }
                }
                BgEvent::OtaDone(Ok(_)) => {
                    self.ota_busy = false;
                    self.ota_stage = 3;
                    self.start_ota_auto_reconnect();
                    need_paint = true;
                }
                BgEvent::OtaDone(Err(e)) => {
                    self.ota_busy = false;
                    self.append_ota_log(format!("失败: {e}"));
                    self.push_toast(e, 2);
                    need_paint = true;
                }
                BgEvent::OtaReconnectFound { port, fw_version } => {
                    if self.ota_reconnect_cancel.load(Ordering::Relaxed) || self.connected {
                        self.ota_reconnecting = false;
                        continue;
                    }
                    self.ota_reconnecting = false;
                    self.refresh_ports();
                    if let Some(p) = self.ports.iter_mut().find(|x| x.path == port) {
                        p.verified_fw = Some(fw_version.clone());
                        p.note = format!("已识别 FF-PowerMeter {fw_version}");
                        p.friendly_name = format!("{} (FF-PowerMeter {fw_version})", p.path);
                        p.is_likely_device = true;
                    }
                    self.ports.sort_by_key(|p| {
                        (p.verified_fw.is_none(), !p.is_likely_device, !p.is_usb, p.path.clone())
                    });
                    if let Some(idx) = self.ports.iter().position(|p| p.path == port) {
                        self.selected_port = idx;
                    }
                    if self.connect_selected_port(self.settings.auto_check_updates || self.fw_check.is_some()) {
                        let msg = format!("已自动重连 {port}（{fw_version}）");
                        self.ota_hint = format!("升级完成，{msg}");
                        self.append_ota_log(msg.clone());
                        self.push_toast(msg, 1);
                    } else {
                        self.ota_hint = format!("检测到 {port}（{fw_version}），但重连失败");
                        self.append_ota_log(format!("自动重连 {port} 失败，请手动连接"));
                    }
                    need_paint = true;
                }
                BgEvent::OtaReconnectTimeout => {
                    if !self.ota_reconnect_cancel.load(Ordering::Relaxed) && self.ota_reconnecting {
                        self.ota_reconnecting = false;
                        self.ota_hint = "自动重连超时，请检查设备并手动连接".into();
                        self.append_ota_log("自动重连超时，请检查设备并手动连接".into());
                        self.push_toast("自动重连超时，请手动连接", 2);
                        need_paint = true;
                    }
                }
                BgEvent::FwCheck(Ok(res), silent) => {
                    self.fw_status = res.reason.clone();
                    if silent && res.update_available && !self.update_popup_open {
                        self.update_popup_pane = 0;
                        self.update_popup_title = format!("发现新固件 v{}", res.manifest.version);
                        self.update_popup_desc = if res.can_ota {
                            "点击前往固件与更新页面升级".into()
                        } else {
                            res.reason.clone()
                        };
                        self.update_popup_open = true;
                        self.update_popup_spring.target = 1.0;
                    }
                    self.fw_notes_scroll = 0.0;
                    self.fw_notes_cache = crate::richtext::parse_rich_notes(res.manifest.changelog.trim());
                    self.fw_check = Some(res);
                    need_paint = true;
                }
                BgEvent::FwCheck(Err(e), silent) => {
                    if !silent {
                        self.fw_status = e.clone();
                        self.push_toast(e, 2);
                        need_paint = true;
                    }
                }
                BgEvent::FwDlProgress(pct) => { self.fw_dl_pct = Some(pct); need_paint = true; }
                BgEvent::FwDlDone(Ok(meta)) => {
                    self.fw_dl_pct = None;
                    if let Some(v) = &meta.version {
                        *self.field_mut(FieldId::OtaVersion) = v.clone();
                    }
                    self.ota_hint = "已下载并校验，点击「开始升级」".into();
                    self.ota_file = Some(meta);
                    self.push_toast("固件已就绪", 1);
                    need_paint = true;
                }
                BgEvent::FwDlDone(Err(e)) => {
                    self.fw_dl_pct = None;
                    self.push_toast(e, 2);
                    need_paint = true;
                }
                BgEvent::AppCheck(Ok(res), _silent) => {
                    self.host_status = if res.up_to_date {
                        format!("已是最新 v{}", updater::SHELL_VERSION)
                    } else if res.is_delta_patch {
                        format!(
                            "发现新版本 v{}（增量补丁 {}）",
                            res.target_version,
                            fmt_bytes(res.download_size)
                        )
                    } else {
                        format!(
                            "发现新版本 v{}（{}）",
                            res.target_version,
                            fmt_bytes(res.download_size)
                        )
                    };
                    if !res.up_to_date {
                        self.update_popup_pane = 1;
                        self.update_popup_title = format!("发现新版本 v{}", res.target_version);
                        self.update_popup_desc = if res.is_delta_patch {
                            format!("增量补丁 {}，点击前往更新", fmt_bytes(res.download_size))
                        } else {
                            format!("安装包 {}，点击前往更新", fmt_bytes(res.download_size))
                        };
                        self.update_popup_open = true;
                        self.update_popup_spring.target = 1.0;
                    }
                    self.host_notes_scroll = 0.0;
                    self.host_notes_cache = crate::richtext::parse_rich_notes(res.release_notes.trim());
                    self.host_check = Some(res);
                    need_paint = true;
                }
                BgEvent::AppCheck(Err(e), silent) => {
                    if !silent {
                        self.host_status = e.clone();
                        self.push_toast(e, 2);
                        need_paint = true;
                    }
                }
                BgEvent::AppDlProgress(pct, msg) => {
                    self.host_dl_pct = Some(pct);
                    self.host_status = msg;
                    need_paint = true;
                }
                BgEvent::AppDlDone(Ok(path)) => {
                    self.host_busy = false;
                    self.host_dl_pct = None;
                    self.host_staged = Some(path);
                    self.host_status = "更新已就绪，点击「重启生效」".into();
                    self.push_toast("更新已就绪", 1);
                    need_paint = true;
                }
                BgEvent::AppDlDone(Err(e)) => {
                    self.host_busy = false;
                    self.host_dl_pct = None;
                    self.host_status = e.clone();
                    self.push_toast(e, 2);
                    need_paint = true;
                }
                BgEvent::ScanDone(found) => {
                    self.scanning_ports = false;
                    if found.is_empty() {
                        if let Some(best) = self.ports.iter().position(|p| p.is_likely_device) {
                            self.selected_port = best;
                            self.scan_status = format!("已预选 {}", self.ports[best].path);
                        } else {
                            self.scan_status = "未识别到功率计设备，可手动选择".into();
                        }
                    } else {
                        for (path, fw) in &found {
                            if let Some(p) = self.ports.iter_mut().find(|x| &x.path == path) {
                                p.verified_fw = Some(fw.clone());
                                p.note = format!("已识别 FF-PowerMeter {fw}");
                                p.friendly_name = format!("{} (FF-PowerMeter {fw})", p.path);
                                p.is_likely_device = true;
                            }
                        }
                        self.ports.sort_by_key(|p| (p.verified_fw.is_none(), !p.is_likely_device, !p.is_usb, p.path.clone()));
                        self.selected_port = 0;
                        let (ref first_path, ref first_fw) = found[0];
                        self.scan_status = format!("已预选 {first_path}（{first_fw}）");
                    }
                    need_paint = true;
                }
            }
        }
        need_paint
    }

    fn on_live(&mut self, s: LiveSample) {
        let u = s.voltage_v as f32;
        let i = s.current_a as f32;
        let p = s.power_w as f32;
        self.stats.push(u, i, p, s.temp_c as f32);
        self.spark_u.push_back(u);
        self.spark_i.push_back(i);
        self.spark_p.push_back(p);
        if self.spark_u.len() > 48 { self.spark_u.pop_front(); }
        if self.spark_i.len() > 48 { self.spark_i.pop_front(); }
        if self.spark_p.len() > 48 { self.spark_p.pop_front(); }
        if !self.chart_paused {
            self.live_points.push_back(ChartPt {
                t_s: s.uptime_s as f32,
                u,
                i,
                p,
                t: s.temp_c as f32,
            });
            while self.live_points.len() > 600 {
                self.live_points.pop_front();
            }
            self.update_y_range();
        }
        // Mirror firmware HOLD & waveform ring buffers (main.c:347-350, ui_frme.c:436-440)
        if !s.hold_active {
            let pt = ChartPt {
                t_s: s.uptime_s as f32,
                u,
                i,
                p,
                t: s.temp_c as f32,
            };
            self.wave_fast_points.push_back(pt.clone());
            while self.wave_fast_points.len() > 120 {
                self.wave_fast_points.pop_front();
            }
            self.wave_slow_div = self.wave_slow_div.saturating_add(1);
            if self.wave_slow_div >= 10 {
                self.wave_slow_div = 0;
                self.wave_slow_points.push_back(pt);
                while self.wave_slow_points.len() > 120 {
                    self.wave_slow_points.pop_front();
                }
            }
            self.mirror_hold_sample = None;
        } else if let Some(h) = self.mirror_hold_sample.as_mut() {
            // Keep readings frozen on HOLD while mirroring live page/sub-state/toast/keys
            h.ui_page = s.ui_page;
            h.ui_page_name = s.ui_page_name.clone();
            h.main_sub = s.main_sub;
            h.wave_ch = s.wave_ch;
            h.wave_slow = s.wave_slow;
            h.set_item = s.set_item;
            h.cfg_dirty = s.cfg_dirty;
            h.toast_active = s.toast_active;
            h.toast_code = s.toast_code;
            h.log_paused = s.log_paused;
            h.flash_ok = s.flash_ok;
            h.hold_active = s.hold_active;
            h.keys_raw = s.keys_raw;
            h.key1_down = s.key1_down;
            h.key2_down = s.key2_down;
        } else {
            self.mirror_hold_sample = Some(s.clone());
        }
        // Sync device-side RST/CLR & SAVED toast events automatically
        let cur_toast = if s.has_ext && s.toast_active { s.toast_code } else { 0 };
        if cur_toast != self.last_toast_code {
            if cur_toast == protocol::toast_code::RST || cur_toast == protocol::toast_code::CLR {
                self.wave_fast_points.clear();
                self.wave_slow_points.clear();
                self.wave_slow_div = 0;
            } else if cur_toast == protocol::toast_code::SAVED && self.connected {
                let ser = self.serial.clone();
                self.spawn_bg(move |q, ep, h| {
                    let r = ser
                        .send_command(protocol::cmd::CFG_GET, &[], 1500)
                        .and_then(|pl| protocol::decode_config(&pl));
                    push_ev(&q, &ep, h, BgEvent::Config(r, false));
                });
            }
            self.last_toast_code = cur_toast;
        }
        self.latest_live = Some(s);
    }

    fn update_y_range(&mut self) {
        let start = self.live_points.len().saturating_sub(self.chart_window);
        let mut lo = f32::INFINITY;
        let mut hi = f32::NEG_INFINITY;
        for pt in self.live_points.iter().skip(start) {
            if self.ch_on[0] { lo = lo.min(pt.u); hi = hi.max(pt.u); }
            if self.ch_on[1] { lo = lo.min(pt.i); hi = hi.max(pt.i); }
            if self.ch_on[2] { lo = lo.min(pt.p); hi = hi.max(pt.p); }
            if self.ch_on[3] { lo = lo.min(pt.t); hi = hi.max(pt.t); }
        }
        if lo.is_finite() && hi.is_finite() {
            let span = (hi - lo).max(1.0);
            self.y_min_s.target = (lo - span * 0.12).max(0.0);
            self.y_max_s.target = hi + span * 0.14;
        }
    }

    pub fn apply_cfg(&mut self, cfg: DeviceConfig, dirty: bool) {
        self.cfg = cfg.clone();
        self.cfg_dirty = dirty;
        *self.field_mut(FieldId::CfgShunt) = cfg.shunt_uohm.to_string();
        *self.field_mut(FieldId::CfgVg) = cfg.v_gain_ppm.to_string();
        *self.field_mut(FieldId::CfgVo) = cfg.v_offset_mv.to_string();
        *self.field_mut(FieldId::CfgIg) = cfg.i_gain_ppm.to_string();
        *self.field_mut(FieldId::CfgIo) = cfg.i_offset_ma.to_string();
        *self.field_mut(FieldId::CfgOvp) = format!("{:.1}", cfg.ovp_mv as f32 / 1000.0);
        *self.field_mut(FieldId::CfgUvp) = format!("{:.1}", cfg.uvp_mv as f32 / 1000.0);
        *self.field_mut(FieldId::CfgOcp) = format!("{:.1}", cfg.ocp_ma as f32 / 1000.0);
        *self.field_mut(FieldId::CfgOpp) = format!("{:.1}", cfg.opp_mw as f32 / 1000.0);
        *self.field_mut(FieldId::CfgOtp) = format!("{:.1}", cfg.otp_01c as f32 / 10.0);
        *self.field_mut(FieldId::CfgVpMin) = format!("{:.1}", cfg.vp_min_mv as f32 / 1000.0);
        *self.field_mut(FieldId::CfgVpMax) = format!("{:.1}", cfg.vp_max_mv as f32 / 1000.0);
        self.tgl_rot.target = if cfg.lcd_rotation != 0 { 1.0 } else { 0.0 };
        self.tgl_inv.target = if cfg.lcd_invert != 0 { 1.0 } else { 0.0 };
        self.tgl_bgr.target = if cfg.lcd_bgr != 0 { 1.0 } else { 0.0 };
        self.sync_anim_springs();
    }

    pub fn sync_anim_springs(&mut self) {
        use protocol::ui_anim_flags as uf;
        let u = self.cfg.ui_anim_flags;
        self.tgl_boot.target = if self.cfg.boot_anim_disable == 0 { 1.0 } else { 0.0 };
        self.tgl_ui_anim.target = if u & uf::DIS_ALL == 0 { 1.0 } else { 0.0 };
        self.tgl_ui_wipe.target = if u & uf::DIS_WIPE == 0 { 1.0 } else { 0.0 };
        self.tgl_ui_pips.target = if u & uf::DIS_PIPS == 0 { 1.0 } else { 0.0 };
        self.tgl_ui_chrome.target = if u & uf::DIS_CHROME == 0 { 1.0 } else { 0.0 };
        self.tgl_ui_bars.target = if u & uf::DIS_BARS == 0 { 1.0 } else { 0.0 };
        self.tgl_ui_slide.target = if u & uf::DIS_SLIDE == 0 { 1.0 } else { 0.0 };
        self.tgl_ui_list.target = if u & uf::DIS_LIST == 0 { 1.0 } else { 0.0 };
        self.tgl_ui_toast.target = if u & uf::DIS_TOAST == 0 { 1.0 } else { 0.0 };
        use protocol::buzzer_flags as bf;
        let b = self.cfg.buzzer_flags;
        self.tgl_buz.target = if b & bf::DIS_ALL == 0 { 1.0 } else { 0.0 };
        self.tgl_buz_ov.target = if b & bf::DIS_OV == 0 { 1.0 } else { 0.0 };
        self.tgl_buz_uv.target = if b & bf::DIS_UV == 0 { 1.0 } else { 0.0 };
        self.tgl_buz_oc.target = if b & bf::DIS_OC == 0 { 1.0 } else { 0.0 };
        self.tgl_buz_op.target = if b & bf::DIS_OP == 0 { 1.0 } else { 0.0 };
        self.tgl_buz_ot.target = if b & bf::DIS_OT == 0 { 1.0 } else { 0.0 };
        self.tgl_buz_err.target = if b & bf::DIS_ERR == 0 { 1.0 } else { 0.0 };
    }

    pub fn is_cfg_field(fid: FieldId) -> bool {
        matches!(
            fid,
            FieldId::CfgShunt
                | FieldId::CfgVg
                | FieldId::CfgVo
                | FieldId::CfgIg
                | FieldId::CfgIo
                | FieldId::CfgOvp
                | FieldId::CfgUvp
                | FieldId::CfgOcp
                | FieldId::CfgOpp
                | FieldId::CfgOtp
                | FieldId::CfgVpMin
                | FieldId::CfgVpMax
        )
    }

    pub fn cfg_version_check(&self) -> Result<(), String> {
        if !self.connected {
            return Err("设备未连接".into());
        }
        let Some(info) = self.device_info.as_ref() else {
            return Err("尚未获取设备固件版本，已禁止修改参数".into());
        };
        check_cfg_version_match(updater::SHELL_VERSION, &info.fw_version)
    }

    pub fn cfg_version_status_label(&self) -> String {
        match self.device_info.as_ref() {
            Some(info) => format!(
                "版本不一致 ({} ≠ v{})，已锁定修改",
                info.fw_version,
                updater::normalize_semver(updater::SHELL_VERSION)
                    .unwrap_or_else(|| updater::SHELL_VERSION.to_string())
            ),
            None => "未获取设备版本，已锁定修改".into(),
        }
    }

    pub fn can_save_cfg(&self) -> bool {
        self.cfg_version_check().is_ok()
    }

    pub fn can_edit_cfg(&self) -> bool {
        !self.connected || self.can_save_cfg()
    }

    pub fn guard_cfg_edit(&mut self) -> bool {
        if self.can_edit_cfg() {
            return true;
        }
        if let Err(msg) = self.cfg_version_check() {
            self.cfg_status = (self.cfg_version_status_label(), 2);
            self.push_toast(msg, 2);
        }
        false
    }

    pub fn read_cfg_from_fields(&self) -> DeviceConfig {
        DeviceConfig {
            shunt_uohm: self.field(FieldId::CfgShunt).parse::<u32>().unwrap_or(500).max(1),
            v_gain_ppm: self.field(FieldId::CfgVg).parse::<u32>().unwrap_or(1_000_000).max(1),
            v_offset_mv: self.field(FieldId::CfgVo).parse::<i32>().unwrap_or(0),
            i_gain_ppm: self.field(FieldId::CfgIg).parse::<u32>().unwrap_or(1_000_000).max(1),
            i_offset_ma: self.field(FieldId::CfgIo).parse::<i32>().unwrap_or(0),
            ovp_mv: (self.field(FieldId::CfgOvp).parse::<f32>().unwrap_or(34.0).max(0.0) * 1000.0).round() as u32,
            uvp_mv: (self.field(FieldId::CfgUvp).parse::<f32>().unwrap_or(0.0).clamp(0.0, 65.535) * 1000.0).round() as u16,
            ocp_ma: (self.field(FieldId::CfgOcp).parse::<f32>().unwrap_or(30.0).max(0.0) * 1000.0).round() as u32,
            opp_mw: (self.field(FieldId::CfgOpp).parse::<f32>().unwrap_or(1000.0).max(0.0) * 1000.0).round() as u32,
            otp_01c: (self.field(FieldId::CfgOtp).parse::<f32>().unwrap_or(60.0) * 10.0).round() as i16,
            vp_min_mv: (self.field(FieldId::CfgVpMin).parse::<f32>().unwrap_or(10.0) * 1000.0).round() as u16,
            vp_max_mv: (self.field(FieldId::CfgVpMax).parse::<f32>().unwrap_or(29.2) * 1000.0).round() as u16,
            ..self.cfg.clone()
        }
    }

    pub fn cancel_ota_reconnect(&mut self) {
        self.ota_reconnect_cancel.store(true, Ordering::Relaxed);
        self.ota_reconnecting = false;
    }

    fn start_ota_auto_reconnect(&mut self) {
        self.ota_reconnect_cancel.store(true, Ordering::Relaxed);
        let cancel = Arc::new(AtomicBool::new(false));
        self.ota_reconnect_cancel = cancel.clone();
        self.ota_reconnecting = true;
        let preferred_port = (!self.port_label.is_empty()).then(|| self.port_label.clone());
        // Release the old COM handle cleanly before the STM32 resets & re-enumerates USB.
        self.serial.disconnect();
        self.ota_hint = "升级已提交，正在等待设备重启并自动重连...".into();
        self.append_ota_log("升级已提交，正在后台自动重连...".into());
        self.push_toast("升级已提交，正在自动重连...", 1);

        let ser = self.serial.clone();
        self.spawn_bg(move |q, ep, h| {
            // Wait for bootloader flash copy & USB re-enumeration.
            if sleep_cancelable(&cancel, std::time::Duration::from_millis(1500)) {
                return;
            }
            let deadline = Instant::now() + std::time::Duration::from_secs(30);
            while Instant::now() < deadline {
                if cancel.load(Ordering::Relaxed) {
                    return;
                }
                let ports = ser.list_ports();
                let candidates = order_reconnect_candidates(&ports, preferred_port.as_deref());
                for path in candidates {
                    if cancel.load(Ordering::Relaxed) {
                        return;
                    }
                    if let Some(fw) = SerialManager::probe_single_port(&path) {
                        if !cancel.load(Ordering::Relaxed) {
                            push_ev(
                                &q,
                                &ep,
                                h,
                                BgEvent::OtaReconnectFound {
                                    port: path,
                                    fw_version: fw,
                                },
                            );
                        }
                        return;
                    }
                }
                if sleep_cancelable(&cancel, std::time::Duration::from_millis(800)) {
                    return;
                }
            }
            if !cancel.load(Ordering::Relaxed) {
                push_ev(&q, &ep, h, BgEvent::OtaReconnectTimeout);
            }
        });
    }

    fn connect_selected_port(&mut self, check_fw_after: bool) -> bool {
        let Some(port) = self.ports.get(self.selected_port).map(|p| p.path.clone()) else {
            self.push_toast("请选择串口", 2);
            return false;
        };
        match self.serial.connect(port.clone(), 115_200) {
            Ok(()) => {
                self.connected = true;
                self.port_label = port.clone();
                self.stream_on = true;
                let ser = self.serial.clone();
                let base = self.settings.update_base_url.clone();
                self.spawn_bg(move |q, ep, h| {
                    let info_r = ser
                        .send_command(protocol::cmd::GET_INFO, &[], 1500)
                        .and_then(|pl| protocol::decode_info(&pl));
                    let dev_opt = info_r.as_ref().ok().cloned();
                    push_ev(&q, &ep, h, BgEvent::Info(info_r));
                    let cfg_r = ser
                        .send_command(protocol::cmd::CFG_GET, &[], 1500)
                        .and_then(|pl| protocol::decode_config(&pl));
                    push_ev(&q, &ep, h, BgEvent::Config(cfg_r, false));
                    let _ = ser.send_command(protocol::cmd::STREAM_CTRL, &[1], 1500);
                    if check_fw_after {
                        let fw_r = ota::check_firmware_update(
                            dev_opt.as_ref(),
                            updater::SHELL_VERSION,
                            &base,
                        );
                        push_ev(&q, &ep, h, BgEvent::FwCheck(fw_r, true));
                    }
                });
                true
            }
            Err(e) => {
                self.push_toast(e, 2);
                false
            }
        }
    }

    fn append_ota_log(&mut self, msg: String) {
        self.append_ota_log_at(unix_secs_now(), msg);
    }

    fn append_ota_log_at(&mut self, ts_sec: u64, msg: String) {
        let sec = ts_sec % 86400;
        let (h, m, s) = (sec / 3600, (sec % 3600) / 60, sec % 60);
        self.ota_logs.push(format!("[{h:02}:{m:02}:{s:02}] {msg}"));
        if self.ota_logs.len() > 80 {
            self.ota_logs.remove(0);
        }
    }

    pub fn load_firmware_path(&mut self, path: PathBuf) {
        match ota::inspect_firmware_file(&path) {
            Ok(meta) => {
                self.ota_hint = if meta.valid_size {
                    if self.connected {
                        "点击「开始升级」".into()
                    } else {
                        "请先连接设备".into()
                    }
                } else {
                    "文件超出 60 KB 上限".into()
                };
                self.ota_file = Some(meta);
            }
            Err(e) => self.push_toast(e, 2),
        }
    }

    pub fn notes_url(&self, action: Action) -> Option<String> {
        match action {
            Action::FwNotes => self.fw_check.as_ref().map(|c| c.manifest.notes_url.clone()),
            Action::AppNotes => self.host_check.as_ref().map(|c| c.notes_url.clone()),
            _ => None,
        }
    }

    pub fn prepare_export(
        &mut self,
        action: Action,
    ) -> Option<(&'static str, &'static str, &'static str, String)> {
        match action {
            Action::ExportLiveCsv => {
                if self.live_points.is_empty() {
                    self.push_toast("暂无数据", 0);
                    return None;
                }
                let mut rows = vec!["t_s,voltage_v,current_a,power_w,temp_c".to_string()];
                for p in &self.live_points {
                    rows.push(format!("{:.2},{:.4},{:.4},{:.3},{:.2}", p.t_s, p.u, p.i, p.p, p.t));
                }
                Some(("ff-powermeter-live.csv", "CSV", "csv", rows.join("\n")))
            }
            Action::LogExportCsv => {
                if self.hist_records.is_empty() {
                    return None;
                }
                let mut rows = vec!["seq,uptime_s,voltage_v,current_a,power_w,temp_c".to_string()];
                for r in &self.hist_records {
                    rows.push(format!(
                        "{},{:.2},{:.4},{:.4},{:.3},{:.2}",
                        r.seq, r.uptime_s, r.voltage_v, r.current_a, r.power_w, r.temp_c
                    ));
                }
                Some(("ff-powermeter-logs.csv", "CSV", "csv", rows.join("\n")))
            }
            Action::LogExportJson => {
                if self.hist_records.is_empty() {
                    return None;
                }
                serde_json::to_string_pretty(&self.hist_records)
                    .ok()
                    .map(|json| ("ff-powermeter-logs.json", "JSON", "json", json))
            }
            _ => None,
        }
    }

    pub fn handle_action(&mut self, action: Action) {
        match action {
            // Handled outside HOST.borrow_mut() in main.rs to avoid Win32 message re-entrancy.
            Action::WinMin | Action::WinMax | Action::WinClose => {}
            Action::ToggleTheme => {
                self.dark = !self.dark;
                self.settings.dark_mode = Some(self.dark);
                let _ = updater::save_settings(&self.settings);
                // DwmSetWindowAttribute is applied outside HOST.borrow_mut() in main.rs.
            }
            Action::Nav(v) => {
                if v != self.view {
                    self.view_dir = if (v as i32) >= (self.view as i32) { 1.0 } else { -1.0 };
                    self.view = v;
                    self.nav_spring.target = v as usize as f32;
                    self.view_enter.snap(0.0);
                    self.view_enter.target = 1.0;
                    self.active_field = None;
                }
            }
            Action::PortDropdown => {
                self.port_menu_open = !self.port_menu_open;
                self.port_menu_spring.target = if self.port_menu_open { 1.0 } else { 0.0 };
                if self.port_menu_open {
                    self.refresh_ports();
                }
            }
            Action::SelectPort(i) => {
                if i < self.ports.len() {
                    self.selected_port = i;
                }
                self.port_menu_open = false;
                self.port_menu_spring.target = 0.0;
            }
            Action::QuickScanPorts => self.trigger_quick_scan(),
            Action::CloseConnectModal => {
                self.connect_modal = false;
                self.connect_modal_spring.target = 0.0;
            }
            Action::ConnectFromModal => {
                self.handle_action(Action::ToggleConnect);
                if self.connected {
                    self.connect_modal = false;
                    self.connect_modal_spring.target = 0.0;
                }
            }
            Action::ModalNoop => {}
            Action::RefreshPorts => {
                self.refresh_ports();
                self.push_toast(format!("检测到 {} 个串口", self.ports.len()), 0);
            }
            Action::ToggleConnect => {
                self.port_menu_open = false;
                self.port_menu_spring.target = 0.0;
                self.cancel_ota_reconnect();
                if self.connected {
                    self.serial.disconnect();
                    return;
                }
                let auto = self.settings.auto_check_updates;
                if self.connect_selected_port(auto) {
                    self.push_toast(format!("已连接 {}", self.port_label), 1);
                }
            }
            Action::ToggleStream => {
                if !self.connected { return; }
                let next = !self.stream_on;
                let ser = self.serial.clone();
                self.spawn_bg(move |q, ep, h| {
                    let r = ser
                        .send_command(protocol::cmd::STREAM_CTRL, &[u8::from(next)], 1500)
                        .and_then(|pl| {
                            if pl.first().copied() == Some(protocol::status::OK) {
                                Ok(next)
                            } else {
                                Err("切换推流失败".into())
                            }
                        });
                    push_ev(&q, &ep, h, BgEvent::StreamSet(r));
                });
            }
            Action::EnergyReset => {
                if !self.connected { return; }
                let ser = self.serial.clone();
                self.spawn_bg(move |q, ep, h| {
                    let r = ser
                        .send_command(protocol::cmd::ENERGY_RESET, &[], 1500)
                        .and_then(|pl| {
                            if pl.first().copied() == Some(protocol::status::OK) {
                                Ok(())
                            } else {
                                Err("清零失败".into())
                            }
                        });
                    push_ev(&q, &ep, h, BgEvent::EnergyReset(r));
                });
            }
            Action::ToggleCh(i) => {
                if (i as usize) < 4 {
                    self.ch_on[i as usize] = !self.ch_on[i as usize];
                    self.update_y_range();
                }
            }
            Action::SetWindow(w) => {
                self.chart_window = w;
                self.update_y_range();
            }
            Action::ToggleSmooth => {
                self.chart_smooth = !self.chart_smooth;
                self.tgl_smooth.target = if self.chart_smooth { 1.0 } else { 0.0 };
            }
            Action::ToggleChartPause => self.chart_paused = !self.chart_paused,
            Action::ClearLive => {
                self.live_points.clear();
                self.wave_fast_points.clear();
                self.wave_slow_points.clear();
                self.wave_slow_div = 0;
                self.spark_u.clear();
                self.spark_i.clear();
                self.spark_p.clear();
            }
            // Handled outside HOST.borrow_mut() in main.rs to avoid modal dialog re-entrancy.
            Action::ExportLiveCsv | Action::LogExportCsv | Action::LogExportJson => {}
            Action::LogInfo => self.trigger_log_info(),
            Action::LogDownload => {
                if !self.connected { return; }
                let start = self.field(FieldId::LogStart).parse::<u32>().unwrap_or(0);
                let total = self.field(FieldId::LogLimit).parse::<u32>().unwrap_or(300).min(protocol::W25Q_LOG_MAX_RECORDS);
                self.log_progress = Some((0, total as usize, 0));
                self.log_status = "读取中...".into();
                let ser = self.serial.clone();
                self.spawn_bg(move |q, ep, h| {
                    let mut recs = Vec::with_capacity((total as usize).min(4096));
                    let mut cursor = start;
                    let target = total as usize;
                    let mut err = None;
                    while recs.len() < target {
                        let batch = (target - recs.len()).min(15) as u8;
                        let pl = protocol::encode_log_read_payload(cursor, batch);
                        match ser
                            .send_command(protocol::cmd::LOG_READ, &pl, 4000)
                            .and_then(|rsp| protocol::decode_log_read(&rsp))
                        {
                            Ok(d) => {
                                if d.count == 0 || d.records.is_empty() {
                                    break;
                                }
                                cursor = d.records.last().unwrap().seq.saturating_add(1);
                                recs.extend(d.records);
                                let pct = ((recs.len() as f32 / target.max(1) as f32) * 100.0).round() as u8;
                                push_ev(&q, &ep, h, BgEvent::LogProgress(recs.len(), target, pct));
                                if d.count < batch {
                                    break;
                                }
                            }
                            Err(e) => {
                                err = Some(e);
                                break;
                            }
                        }
                    }
                    push_ev(&q, &ep, h, BgEvent::LogsDone(match err { Some(e) => Err(e), None => Ok(recs) }));
                });
            }
            Action::LogClearOpen => {
                if self.connected {
                    self.modal_clear = true;
                    self.modal_spring.target = 1.0;
                }
            }
            Action::LogClearCancel => {
                self.modal_clear = false;
                self.modal_spring.target = 0.0;
            }
            Action::LogClearConfirm => {
                self.modal_clear = false;
                self.modal_spring.target = 0.0;
                self.log_status = "正在清空（约 10~30 秒，请勿断开）...".into();
                let ser = self.serial.clone();
                self.spawn_bg(move |q, ep, h| {
                    let r = ser
                        .send_command(protocol::cmd::LOG_CLEAR, &[], 35_000)
                        .and_then(|pl| {
                            if pl.first().copied() == Some(protocol::status::OK) {
                                Ok(())
                            } else {
                                Err("清空失败".into())
                            }
                        });
                    push_ev(&q, &ep, h, BgEvent::LogsCleared(r));
                });
            }
            Action::CfgRead => {
                if !self.connected { return; }
                let ser = self.serial.clone();
                self.spawn_bg(move |q, ep, h| {
                    let r = ser
                        .send_command(protocol::cmd::CFG_GET, &[], 1500)
                        .and_then(|pl| protocol::decode_config(&pl));
                    push_ev(&q, &ep, h, BgEvent::Config(r, true));
                });
            }
            Action::CfgDefaults => {
                if !self.guard_cfg_edit() { return; }
                self.apply_cfg(default_config(), true);
            }
            Action::CfgSave => {
                if let Err(msg) = self.cfg_version_check() {
                    if self.connected {
                        self.cfg_status = (self.cfg_version_status_label(), 2);
                    }
                    self.push_toast(msg, 2);
                    return;
                }
                let cfg = self.read_cfg_from_fields();
                let encoded = protocol::encode_config(&cfg);
                let ser = self.serial.clone();
                self.spawn_bg(move |q, ep, h| {
                    let r = ser
                        .send_command(protocol::cmd::CFG_SET, &encoded, 3000)
                        .and_then(|pl| {
                            if pl.first().copied() == Some(protocol::status::OK) {
                                Ok(())
                            } else {
                                Err("保存失败".into())
                            }
                        });
                    push_ev(&q, &ep, h, BgEvent::ConfigSaved(r));
                });
            }
            Action::CfgToggleRot => {
                if !self.guard_cfg_edit() { return; }
                self.cfg.lcd_rotation = u8::from(self.cfg.lcd_rotation == 0);
                self.tgl_rot.target = self.cfg.lcd_rotation as f32;
                self.cfg_dirty = true;
            }
            Action::CfgToggleInv => {
                if !self.guard_cfg_edit() { return; }
                self.cfg.lcd_invert = u8::from(self.cfg.lcd_invert == 0);
                self.tgl_inv.target = self.cfg.lcd_invert as f32;
                self.cfg_dirty = true;
            }
            Action::CfgToggleBgr => {
                if !self.guard_cfg_edit() { return; }
                self.cfg.lcd_bgr = u8::from(self.cfg.lcd_bgr == 0);
                self.tgl_bgr.target = self.cfg.lcd_bgr as f32;
                self.cfg_dirty = true;
            }
            Action::CfgToggleBootAnim => {
                if !self.guard_cfg_edit() { return; }
                self.cfg.boot_anim_disable = u8::from(self.cfg.boot_anim_disable == 0);
                self.sync_anim_springs();
                self.cfg_dirty = true;
            }
            Action::CfgSetBootHold(v) => {
                if !self.guard_cfg_edit() { return; }
                if v <= protocol::boot_anim_hold::LONG {
                    self.cfg.boot_anim_hold = v;
                    self.cfg_dirty = true;
                }
            }
            Action::CfgToggleUiAnimMaster => {
                if !self.guard_cfg_edit() { return; }
                self.cfg.ui_anim_flags ^= protocol::ui_anim_flags::DIS_ALL;
                self.sync_anim_springs();
                self.cfg_dirty = true;
            }
            Action::CfgToggleUiWipe => {
                if !self.guard_cfg_edit() { return; }
                self.cfg.ui_anim_flags ^= protocol::ui_anim_flags::DIS_WIPE;
                self.sync_anim_springs();
                self.cfg_dirty = true;
            }
            Action::CfgToggleUiPips => {
                if !self.guard_cfg_edit() { return; }
                self.cfg.ui_anim_flags ^= protocol::ui_anim_flags::DIS_PIPS;
                self.sync_anim_springs();
                self.cfg_dirty = true;
            }
            Action::CfgToggleUiChrome => {
                if !self.guard_cfg_edit() { return; }
                self.cfg.ui_anim_flags ^= protocol::ui_anim_flags::DIS_CHROME;
                self.sync_anim_springs();
                self.cfg_dirty = true;
            }
            Action::CfgToggleUiBars => {
                if !self.guard_cfg_edit() { return; }
                self.cfg.ui_anim_flags ^= protocol::ui_anim_flags::DIS_BARS;
                self.sync_anim_springs();
                self.cfg_dirty = true;
            }
            Action::CfgToggleUiSlide => {
                if !self.guard_cfg_edit() { return; }
                self.cfg.ui_anim_flags ^= protocol::ui_anim_flags::DIS_SLIDE;
                self.sync_anim_springs();
                self.cfg_dirty = true;
            }
            Action::CfgToggleUiList => {
                if !self.guard_cfg_edit() { return; }
                self.cfg.ui_anim_flags ^= protocol::ui_anim_flags::DIS_LIST;
                self.sync_anim_springs();
                self.cfg_dirty = true;
            }
            Action::CfgToggleUiToast => {
                if !self.guard_cfg_edit() { return; }
                self.cfg.ui_anim_flags ^= protocol::ui_anim_flags::DIS_TOAST;
                self.sync_anim_springs();
                self.cfg_dirty = true;
            }
            Action::CfgSetAnimSpeed(v) => {
                if !self.guard_cfg_edit() { return; }
                if v <= protocol::anim_speed::SLOW {
                    self.cfg.anim_speed = v;
                    self.cfg_dirty = true;
                }
            }
            Action::CfgToggleBuzzerMaster => {
                if !self.guard_cfg_edit() { return; }
                self.cfg.buzzer_flags ^= protocol::buzzer_flags::DIS_ALL;
                self.sync_anim_springs();
                self.cfg_dirty = true;
            }
            Action::CfgToggleBuzzerFlag(bit) => {
                if !self.guard_cfg_edit() { return; }
                self.cfg.buzzer_flags ^= bit;
                self.sync_anim_springs();
                self.cfg_dirty = true;
            }
            Action::CfgSetBuzzerSound(v) => {
                if !self.guard_cfg_edit() { return; }
                if v <= protocol::buzzer_sound::HI_LO {
                    self.cfg.buzzer_sound = v;
                    self.cfg_dirty = true;
                }
            }
            Action::CfgSetBuzzerVolume(v) => {
                if !self.guard_cfg_edit() { return; }
                if v <= protocol::buzzer_volume::HIGH {
                    self.cfg.buzzer_volume = v;
                    self.cfg_dirty = true;
                }
            }
            Action::BuzzerTest => {
                if !self.connected { return; }
                let snd = self.cfg.buzzer_sound;
                let vol = self.cfg.buzzer_volume;
                let ser = self.serial.clone();
                let name = protocol::buzzer_sound::NAMES.get(snd as usize).copied().unwrap_or("默认");
                self.push_toast(&format!("试听音效: {name}"), 1);
                self.spawn_bg(move |q, ep, h| {
                    let r = ser.send_command(protocol::cmd::BUZZER_TEST, &[snd, vol], 1000);
                    if let Err(e) = r {
                        push_ev(&q, &ep, h, BgEvent::Serial(SerialEvent::Log(format!("蜂鸣器试听失败: {e}"))));
                    }
                });
            }
            Action::OtaPane(p) => {
                self.ota_pane = p;
                self.ota_seg.target = p as f32;
            }
            Action::FwCheck => {
                self.fw_status = "检查中...".into();
                let dev = self.device_info.clone();
                let base = self.settings.update_base_url.clone();
                self.spawn_bg(move |q, ep, h| {
                    let r = ota::check_firmware_update(dev.as_ref(), updater::SHELL_VERSION, &base);
                    push_ev(&q, &ep, h, BgEvent::FwCheck(r, false));
                });
            }
            Action::FwDownload => {
                let Some(check) = &self.fw_check else { return };
                let manifest = check.manifest.clone();
                let base = self.settings.update_base_url.clone();
                let cache = updater::app_data_dir().join("firmware-cache");
                self.fw_dl_pct = Some(0);
                self.spawn_bg(move |q, ep, h| {
                    let q2 = q.clone();
                    let ep2 = ep.clone();
                    let r = ota::download_and_verify_firmware(&manifest, cache, &base, |pct| {
                        push_ev(&q2, &ep2, h, BgEvent::FwDlProgress(pct));
                    });
                    push_ev(&q, &ep, h, BgEvent::FwDlDone(r));
                });
            }
            // Handled outside HOST.borrow_mut() in main.rs so ShellExecuteW / FileOpenDialog
            // cannot pump COM/DDE/Win32 messages re-entrantly while HOST is borrowed.
            Action::FwNotes | Action::AppNotes | Action::OtaPick => {}
            Action::OtaStart => {
                if !self.connected || self.ota_busy { return; }
                let Some(meta) = &self.ota_file else { return };
                if !meta.valid_size { return; }
                let path = PathBuf::from(&meta.file_path);
                self.cancel_ota_reconnect();
                let ver = self.field(FieldId::OtaVersion).to_string();
                let ser = self.serial.clone();
                self.ota_busy = true;
                self.ota_stage = 0;
                self.ota_pct = 0;
                self.ota_logs.clear();
                self.spawn_bg(move |q, ep, h| {
                    let q2 = q.clone();
                    let ep2 = ep.clone();
                    let r = ota::run_ota_update(&ser, &path, &ver, |stage, pct, spd, msg| {
                        push_ev(&q2, &ep2, h, BgEvent::OtaProgress(stage, pct, spd, msg, unix_secs_now()));
                    });
                    push_ev(&q, &ep, h, BgEvent::OtaDone(r));
                });
            }
            Action::AppCheck => {
                self.host_status = "检查中...".into();
                self.host_staged = None;
                let base = self.settings.update_base_url.clone();
                self.spawn_bg(move |q, ep, h| {
                    let r = updater::check_host_update(&base);
                    push_ev(&q, &ep, h, BgEvent::AppCheck(r, false));
                });
            }
            Action::AppAction => {
                if let Some(staged) = self.host_staged.take() {
                    match updater::schedule_exe_swap_and_restart(&staged) {
                        Ok(()) => {
                            self.serial.disconnect();
                            unsafe {
                                let _ = PostMessageW(
                                    Some(self.hwnd),
                                    windows::Win32::UI::WindowsAndMessaging::WM_CLOSE,
                                    WPARAM(0),
                                    LPARAM(0),
                                );
                            }
                        }
                        Err(e) => self.push_toast(e, 2),
                    }
                    return;
                }
                let Some(check) = &self.host_check else { return };
                let Some(shell) = check.shell.clone() else { return };
                if self.host_busy { return; }
                self.host_busy = true;
                let base = self.settings.update_base_url.clone();
                self.spawn_bg(move |q, ep, h| {
                    let q2 = q.clone();
                    let ep2 = ep.clone();
                    let r = updater::apply_shell_update(&shell, &base, |pct, msg| {
                        push_ev(&q2, &ep2, h, BgEvent::AppDlProgress(pct, msg));
                    });
                    push_ev(&q, &ep, h, BgEvent::AppDlDone(r));
                });
            }
            Action::ToggleAutoCheck => {
                self.settings.auto_check_updates = !self.settings.auto_check_updates;
                self.tgl_auto.target = if self.settings.auto_check_updates { 1.0 } else { 0.0 };
            }
            Action::UpdSave => {
                self.settings.update_base_url = self.field(FieldId::UpdBaseUrl).trim().to_string();
                match updater::save_settings(&self.settings) {
                    Ok(()) => self.upd_status = ("已保存".into(), 1),
                    Err(e) => self.upd_status = (e, 2),
                }
            }
            Action::UpdReset => {
                *self.field_mut(FieldId::UpdBaseUrl) = String::new();
                self.settings.update_base_url.clear();
                let _ = updater::save_settings(&self.settings);
                self.upd_status = ("已恢复默认".into(), 0);
            }
            Action::JumpToUpdate => {
                let pane = self.update_popup_pane;
                self.update_popup_open = false;
                self.update_popup_spring.target = 0.0;
                if self.connect_modal {
                    self.connect_modal = false;
                    self.connect_modal_spring.target = 0.0;
                }
                self.handle_action(Action::Nav(ViewId::Ota));
                self.handle_action(Action::OtaPane(pane));
            }
            Action::DismissUpdatePopup => {
                self.update_popup_open = false;
                self.update_popup_spring.target = 0.0;
            }
            Action::ToggleHideStream => {
                self.hide_stream = !self.hide_stream;
                self.tgl_hide.target = if self.hide_stream { 1.0 } else { 0.0 };
            }
            Action::ConsoleClear => self.raw_lines.clear(),
            Action::ManualCmdPrev => {
                self.manual_cmd_idx = (self.manual_cmd_idx + MANUAL_CMDS.len() - 1) % MANUAL_CMDS.len();
            }
            Action::ManualCmdNext => {
                self.manual_cmd_idx = (self.manual_cmd_idx + 1) % MANUAL_CMDS.len();
            }
            Action::ManualSend => {
                if !self.connected { return; }
                let cmd = MANUAL_CMDS[self.manual_cmd_idx].0;
                if cmd == protocol::cmd::CFG_SET {
                    if let Err(msg) = self.cfg_version_check() {
                        self.push_toast(msg, 2);
                        return;
                    }
                }
                let clean: String = self
                    .field(FieldId::ManualHex)
                    .chars()
                    .filter(|c| c.is_ascii_hexdigit())
                    .collect();
                if clean.len() % 2 != 0 {
                    self.push_toast("Hex 长度必须为偶数", 2);
                    return;
                }
                let mut pl = Vec::new();
                for i in (0..clean.len()).step_by(2) {
                    if let Ok(b) = u8::from_str_radix(&clean[i..i + 2], 16) {
                        pl.push(b);
                    }
                }
                let ser = self.serial.clone();
                self.spawn_bg(move |q, ep, h| {
                    let r = ser.send_command(cmd, &pl, 3000).map(|rsp| {
                        let code = rsp.first().copied().unwrap_or(0xFF);
                        (cmd, code, protocol::status_name(code).to_string())
                    });
                    push_ev(&q, &ep, h, BgEvent::ManualResult(r));
                });
            }
            Action::FocusField(fid) => {
                if Self::is_cfg_field(fid) && !self.guard_cfg_edit() {
                    return;
                }
                self.active_field = Some(fid);
                self.caret_blink = 0.0;
            }
        }
    }

    fn trigger_log_info(&self) {
        if !self.connected { return; }
        let ser = self.serial.clone();
        self.spawn_bg(move |q, ep, h| {
            let r = ser
                .send_command(protocol::cmd::LOG_INFO, &[], 1500)
                .and_then(|pl| protocol::decode_log_info(&pl));
            push_ev(&q, &ep, h, BgEvent::LogInfo(r));
        });
    }
}

pub fn apply_dwm_chrome_hwnd(hwnd: HWND, dark: bool) {
    let dark_val: i32 = if dark { 1 } else { 0 };
    let corner = DWMWCP_ROUND;
    unsafe {
        let _ = DwmSetWindowAttribute(
            hwnd,
            DWMWA_USE_IMMERSIVE_DARK_MODE,
            &dark_val as *const i32 as *const _,
            std::mem::size_of::<i32>() as u32,
        );
        let _ = DwmSetWindowAttribute(
            hwnd,
            DWMWA_WINDOW_CORNER_PREFERENCE,
            &corner as *const _ as *const _,
            std::mem::size_of_val(&corner) as u32,
        );
    }
}

fn sleep_cancelable(cancel: &AtomicBool, dur: std::time::Duration) -> bool {
    let step = std::time::Duration::from_millis(100);
    let mut rem = dur;
    while !rem.is_zero() {
        if cancel.load(Ordering::Relaxed) {
            return true;
        }
        let s = rem.min(step);
        thread::sleep(s);
        rem = rem.saturating_sub(s);
    }
    cancel.load(Ordering::Relaxed)
}

fn order_reconnect_candidates(ports: &[PortEntry], preferred: Option<&str>) -> Vec<String> {
    let has_usb = ports.iter().any(|p| p.is_usb);
    let mut items: Vec<&PortEntry> = ports
        .iter()
        .filter(|p| {
            let is_pref = preferred.is_some_and(|pref| pref.eq_ignore_ascii_case(&p.path));
            is_pref || !has_usb || p.is_usb
        })
        .collect();
    items.sort_by_key(|p| {
        let is_pref = preferred.is_some_and(|pref| pref.eq_ignore_ascii_case(&p.path));
        (!is_pref, !p.is_likely_device, !p.is_usb, p.path.as_str())
    });
    items.into_iter().map(|p| p.path.clone()).collect()
}

fn unix_secs_now() -> u64 {
    SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .map(|d| d.as_secs())
        .unwrap_or(0)
}

fn push_ev(q: &Arc<Mutex<VecDeque<BgEvent>>>, pending: &Arc<AtomicBool>, hwnd: HWND, ev: BgEvent) {
    let should_post = {
        q.lock().unwrap().push_back(ev);
        !pending.swap(true, Ordering::AcqRel)
    };
    if should_post {
        unsafe {
            let _ = PostMessageW(Some(hwnd), WM_APP_EVENT, WPARAM(0), LPARAM(0));
        }
    }
}

pub fn check_cfg_version_match(host_version: &str, fw_version: &str) -> Result<(), String> {
    let host_ver = updater::normalize_semver(host_version)
        .ok_or_else(|| format!("上位机版本号无效: {host_version}"))?;
    let fw_ver = updater::normalize_semver(fw_version)
        .ok_or_else(|| format!("设备固件版本格式无效: {fw_version}"))?;
    if fw_ver == host_ver {
        Ok(())
    } else {
        Err(format!(
            "固件版本 (v{fw_ver}) 与上位机版本 (v{host_ver}) 不一致，已禁止修改参数"
        ))
    }
}

pub fn default_config() -> DeviceConfig {
    DeviceConfig {
        magic: 0x43464731,
        seq: 0,
        shunt_uohm: 500,
        v_gain_ppm: 1_000_000,
        v_offset_mv: 0,
        i_gain_ppm: 1_000_000,
        i_offset_ma: 0,
        ovp_mv: 34_000,
        ocp_ma: 30_000,
        otp_01c: 600,
        vp_min_mv: 10_000,
        vp_max_mv: 29_200,
        backlight_pct: 100,
        lcd_rotation: 0,
        lcd_invert: 1,
        lcd_bgr: 0,
        boot_anim_disable: 0,
        ui_anim_flags: 0,
        anim_speed: 0,
        boot_anim_hold: 0,
        uvp_mv: 0,
        opp_mw: 1_000_000,
        buzzer_flags: 0,
        buzzer_sound: 0,
        buzzer_volume: 0,
        crc32: 0,
    }
}

pub fn fmt_bytes(n: usize) -> String {
    if n < 1024 {
        format!("{n} B")
    } else if n < 1024 * 1024 {
        format!("{:.1} KB", n as f64 / 1024.0)
    } else {
        format!("{:.2} MB", n as f64 / (1024.0 * 1024.0))
    }
}

pub fn fmt_duration(total_s: f32) -> String {
    let s = total_s.max(0.0) as u32;
    format!("{:02}:{:02}:{:02}", s / 3600, (s % 3600) / 60, s % 60)
}

fn system_prefers_dark() -> bool {
    use windows::Win32::System::Registry::{RegGetValueW, HKEY_CURRENT_USER, RRF_RT_REG_DWORD};
    let mut val: u32 = 1;
    let mut size = std::mem::size_of::<u32>() as u32;
    let sub: Vec<u16> = r"Software\Microsoft\Windows\CurrentVersion\Themes\Personalize\0"
        .replace(r"\0", "\0")
        .encode_utf16()
        .collect();
    let name: Vec<u16> = "AppsUseLightTheme\0".encode_utf16().collect();
    let ok = unsafe {
        RegGetValueW(
            HKEY_CURRENT_USER,
            PCWSTR(sub.as_ptr()),
            PCWSTR(name.as_ptr()),
            RRF_RT_REG_DWORD,
            None,
            Some(&mut val as *mut u32 as *mut _),
            Some(&mut size),
        )
        .is_ok()
    };
    if ok { val == 0 } else { true }
}

pub fn open_url(url: &str) -> Result<(), String> {
    crate::http::validate_safe_url(url, false)?;
    let w: Vec<u16> = url.encode_utf16().chain(std::iter::once(0)).collect();
    unsafe {
        let co_ok = CoInitializeEx(None, COINIT_APARTMENTTHREADED).is_ok();
        let hinst = ShellExecuteW(None, None, PCWSTR(w.as_ptr()), None, None, SW_SHOWNORMAL);
        if co_ok {
            CoUninitialize();
        }
        if (hinst.0 as isize) <= 32 {
            return Err(format!("无法打开链接 (错误码 {})", hinst.0 as isize));
        }
    }
    Ok(())
}

pub fn pick_firmware_dialog(hwnd: HWND) -> Option<PathBuf> {
    unsafe {
        let co_ok = CoInitializeEx(None, COINIT_APARTMENTTHREADED).is_ok();
        let res = (|| -> Option<PathBuf> {
            let dlg: IFileOpenDialog = CoCreateInstance(&FileOpenDialog, None, CLSCTX_INPROC_SERVER).ok()?;
            let name: Vec<u16> = "固件文件 (.bin)\0".encode_utf16().collect();
            let spec: Vec<u16> = "*.bin\0".encode_utf16().collect();
            let filters = [COMDLG_FILTERSPEC {
                pszName: PCWSTR(name.as_ptr()),
                pszSpec: PCWSTR(spec.as_ptr()),
            }];
            let _ = dlg.SetFileTypes(&filters);
            if let Ok(opt) = dlg.GetOptions() {
                let _ = dlg.SetOptions(opt | FOS_FILEMUSTEXIST);
            }
            dlg.Show(Some(hwnd)).ok()?;
            let item = dlg.GetResult().ok()?;
            let pw = item.GetDisplayName(SIGDN_FILESYSPATH).ok()?;
            let s = pw.to_string().ok()?;
            CoTaskMemFree(Some(pw.0 as *const _));
            Some(PathBuf::from(s))
        })();
        if co_ok {
            CoUninitialize();
        }
        res
    }
}

pub fn save_file_dialog(hwnd: HWND, default_name: &str, label: &str, ext: &str) -> Option<PathBuf> {
    unsafe {
        let co_ok = CoInitializeEx(None, COINIT_APARTMENTTHREADED).is_ok();
        let res = (|| -> Option<PathBuf> {
            let dlg: IFileSaveDialog = CoCreateInstance(&FileSaveDialog, None, CLSCTX_INPROC_SERVER).ok()?;
            let name: Vec<u16> = format!("{label}\0").encode_utf16().collect();
            let spec: Vec<u16> = format!("*.{ext}\0").encode_utf16().collect();
            let def: Vec<u16> = format!("{default_name}\0").encode_utf16().collect();
            let def_ext: Vec<u16> = format!("{ext}\0").encode_utf16().collect();
            let filters = [COMDLG_FILTERSPEC {
                pszName: PCWSTR(name.as_ptr()),
                pszSpec: PCWSTR(spec.as_ptr()),
            }];
            let _ = dlg.SetFileTypes(&filters);
            let _ = dlg.SetDefaultExtension(PCWSTR(def_ext.as_ptr()));
            let _ = dlg.SetFileName(PCWSTR(def.as_ptr()));
            if let Ok(opt) = dlg.GetOptions() {
                let _ = dlg.SetOptions(opt | FOS_OVERWRITEPROMPT);
            }
            dlg.Show(Some(hwnd)).ok()?;
            let item = dlg.GetResult().ok()?;
            let pw = item.GetDisplayName(SIGDN_FILESYSPATH).ok()?;
            let s = pw.to_string().ok()?;
            CoTaskMemFree(Some(pw.0 as *const _));
            Some(PathBuf::from(s))
        })();
        if co_ok {
            CoUninitialize();
        }
        res
    }
}

pub fn read_clipboard_text(hwnd: HWND) -> Option<String> {
    unsafe {
        if OpenClipboard(Some(hwnd)).is_err() {
            return None;
        }
        let res = (|| {
            let h: HANDLE = GetClipboardData(CF_UNICODETEXT).ok()?;
            let hg = HGLOBAL(h.0);
            let ptr = GlobalLock(hg) as *const u16;
            if ptr.is_null() {
                return None;
            }
            let mut len = 0usize;
            while *ptr.add(len) != 0 && len < 4096 {
                len += 1;
            }
            let slice = std::slice::from_raw_parts(ptr, len);
            let text = String::from_utf16_lossy(slice);
            let _ = GlobalUnlock(hg);
            Some(text)
        })();
        let _ = CloseClipboard();
        res
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn mk_port(path: &str, is_usb: bool, is_likely_device: bool) -> PortEntry {
        PortEntry {
            path: path.into(),
            note: String::new(),
            friendly_name: path.into(),
            is_likely_device,
            is_usb,
            verified_fw: None,
        }
    }

    #[test]
    fn reconnect_candidates_prioritize_preferred_then_likely_usb() {
        let ports = vec![
            mk_port("COM1", false, false),
            mk_port("COM10", true, false),
            mk_port("COM22", true, true),
            mk_port("COM5", true, false),
        ];
        assert_eq!(
            order_reconnect_candidates(&ports, Some("COM5")),
            vec!["COM5", "COM22", "COM10"]
        );
        assert_eq!(
            order_reconnect_candidates(&ports, Some("com1")),
            vec!["COM1", "COM22", "COM10", "COM5"]
        );
        assert_eq!(
            order_reconnect_candidates(&ports, None),
            vec!["COM22", "COM10", "COM5"]
        );
    }

    #[test]
    fn sleep_cancelable_exits_immediately_when_cancelled() {
        let cancel = AtomicBool::new(true);
        let start = Instant::now();
        assert!(sleep_cancelable(&cancel, std::time::Duration::from_secs(5)));
        assert!(start.elapsed() < std::time::Duration::from_millis(100));
    }

    #[test]
    fn cfg_version_match_requires_exact_semver() {
        assert!(check_cfg_version_match("1.4.2", "v1.4.2").is_ok());
        assert!(check_cfg_version_match("v1.4.2", "1.4.2").is_ok());
        assert!(check_cfg_version_match("1.4.2", "v1.4.1").is_err());
        assert!(check_cfg_version_match("1.4.2", "v1.5.0").is_err());
        assert!(check_cfg_version_match("1.4.2", "v2.4.2").is_err());
        assert!(check_cfg_version_match("1.4.2", "invalid").is_err());
        assert!(check_cfg_version_match("invalid", "v1.4.2").is_err());
    }
}
