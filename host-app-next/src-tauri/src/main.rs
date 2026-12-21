#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]

mod ota;
mod protocol;
mod serial;
mod updater;

use ota::{FirmwareCheckResult, FirmwareFileMeta, FirmwareManifest};
use protocol::{DeviceConfig, DeviceInfo, LiveSample, LogInfo, LogRecord};
use serial::{ConnectionStatus, PortEntry, SerialManager};
use std::path::PathBuf;
use std::sync::Mutex;
use tauri::http::{header::CONTENT_TYPE, Response, StatusCode};
use tauri::{AppHandle, Emitter, Manager, State};
use updater::{
    AppRuntimeInfo, AppSettings, HostUpdateCheckResult, ShellAssetManifest, UiAssetManifest,
};

struct AppState {
    serial: SerialManager,
    staged_shell: Mutex<Option<PathBuf>>,
}

#[tauri::command]
fn list_ports(state: State<'_, AppState>) -> Vec<PortEntry> {
    state.serial.list_ports()
}

#[tauri::command]
fn connect_port(
    state: State<'_, AppState>,
    port_path: String,
    baud_rate: Option<u32>,
) -> Result<ConnectionStatus, String> {
    state.serial.connect(port_path, baud_rate.unwrap_or(115_200))
}

#[tauri::command]
fn disconnect_port(state: State<'_, AppState>) -> ConnectionStatus {
    state.serial.disconnect();
    ConnectionStatus {
        connected: false,
        port_path: None,
    }
}

#[tauri::command]
async fn cmd_get_info(state: State<'_, AppState>) -> Result<DeviceInfo, String> {
    let pl = state
        .serial
        .send_command(protocol::cmd::GET_INFO, &[], 1500)
        .await?;
    if pl.first().copied() != Some(protocol::status::OK) {
        return Err(format!(
            "GET_INFO 失败: {}",
            protocol::status_name(pl.first().copied().unwrap_or(0xFF))
        ));
    }
    protocol::decode_info(&pl)
}

#[tauri::command]
async fn cmd_get_live(state: State<'_, AppState>) -> Result<LiveSample, String> {
    let pl = state
        .serial
        .send_command(protocol::cmd::GET_LIVE, &[], 1500)
        .await?;
    if pl.first().copied() != Some(protocol::status::OK) {
        return Err(format!(
            "GET_LIVE 失败: {}",
            protocol::status_name(pl.first().copied().unwrap_or(0xFF))
        ));
    }
    protocol::decode_live(&pl)
}

#[tauri::command]
async fn cmd_set_stream(state: State<'_, AppState>, enabled: bool) -> Result<bool, String> {
    let pl = state
        .serial
        .send_command(protocol::cmd::STREAM_CTRL, &[u8::from(enabled)], 1500)
        .await?;
    if pl.first().copied() != Some(protocol::status::OK) {
        return Err(format!(
            "STREAM_CTRL 失败: {}",
            protocol::status_name(pl.first().copied().unwrap_or(0xFF))
        ));
    }
    Ok(enabled)
}

#[tauri::command]
async fn cmd_energy_reset(state: State<'_, AppState>) -> Result<(), String> {
    let pl = state
        .serial
        .send_command(protocol::cmd::ENERGY_RESET, &[], 1500)
        .await?;
    if pl.first().copied() != Some(protocol::status::OK) {
        return Err(format!(
            "ENERGY_RESET 失败: {}",
            protocol::status_name(pl.first().copied().unwrap_or(0xFF))
        ));
    }
    Ok(())
}

#[tauri::command]
async fn cmd_log_info(state: State<'_, AppState>) -> Result<LogInfo, String> {
    let pl = state
        .serial
        .send_command(protocol::cmd::LOG_INFO, &[], 1500)
        .await?;
    if pl.first().copied() != Some(protocol::status::OK) {
        return Err(format!(
            "LOG_INFO 失败: {}",
            protocol::status_name(pl.first().copied().unwrap_or(0xFF))
        ));
    }
    protocol::decode_log_info(&pl)
}

#[derive(Clone, serde::Serialize)]
#[serde(rename_all = "camelCase")]
struct LogBatchProgress {
    loaded: usize,
    total: usize,
    pct: u8,
}

#[tauri::command]
async fn cmd_download_logs(
    app: AppHandle,
    state: State<'_, AppState>,
    start_seq: u32,
    total_count: u32,
) -> Result<Vec<LogRecord>, String> {
    let target = total_count.min(protocol::W25Q_LOG_MAX_RECORDS) as usize;
    let mut records = Vec::with_capacity(target.min(4096));
    let mut cursor = start_seq;

    while records.len() < target {
        let batch = (target - records.len()).min(15) as u8;
        let pl = protocol::encode_log_read_payload(cursor, batch);
        let rsp = state
            .serial
            .send_command(protocol::cmd::LOG_READ, &pl, 4000)
            .await?;
        if rsp.first().copied() != Some(protocol::status::OK) {
            return Err(format!(
                "LOG_READ 失败 @{cursor}: {}",
                protocol::status_name(rsp.first().copied().unwrap_or(0xFF))
            ));
        }
        let decoded = protocol::decode_log_read(&rsp)?;
        if decoded.count == 0 || decoded.records.is_empty() {
            break;
        }
        cursor = decoded.records.last().unwrap().seq.saturating_add(1);
        records.extend(decoded.records);
        let pct = ((records.len() as f64 / target.max(1) as f64) * 100.0)
            .round()
            .clamp(0.0, 100.0) as u8;
        let _ = app.emit(
            "logs:progress",
            LogBatchProgress {
                loaded: records.len(),
                total: target,
                pct,
            },
        );
        if decoded.count < batch {
            break;
        }
    }

    Ok(records)
}

#[tauri::command]
async fn cmd_clear_logs(state: State<'_, AppState>) -> Result<(), String> {
    let pl = state
        .serial
        .send_command(protocol::cmd::LOG_CLEAR, &[], 35_000)
        .await?;
    if pl.first().copied() != Some(protocol::status::OK) {
        return Err(format!(
            "LOG_CLEAR 失败: {}",
            protocol::status_name(pl.first().copied().unwrap_or(0xFF))
        ));
    }
    Ok(())
}

#[tauri::command]
async fn cmd_get_config(state: State<'_, AppState>) -> Result<DeviceConfig, String> {
    let pl = state
        .serial
        .send_command(protocol::cmd::CFG_GET, &[], 1500)
        .await?;
    if pl.first().copied() != Some(protocol::status::OK) {
        return Err(format!(
            "CFG_GET 失败: {}",
            protocol::status_name(pl.first().copied().unwrap_or(0xFF))
        ));
    }
    protocol::decode_config(&pl)
}

#[tauri::command]
async fn cmd_set_config(state: State<'_, AppState>, cfg: DeviceConfig) -> Result<(), String> {
    let encoded = protocol::encode_config(&cfg);
    let pl = state
        .serial
        .send_command(protocol::cmd::CFG_SET, &encoded, 3000)
        .await?;
    if pl.first().copied() != Some(protocol::status::OK) {
        return Err(format!(
            "CFG_SET 失败: {}",
            protocol::status_name(pl.first().copied().unwrap_or(0xFF))
        ));
    }
    Ok(())
}

#[derive(serde::Serialize)]
#[serde(rename_all = "camelCase")]
struct ManualCmdResult {
    status: u8,
    status_name: &'static str,
    hex: String,
}

#[tauri::command]
async fn cmd_manual(
    state: State<'_, AppState>,
    cmd: u8,
    hex_payload: String,
) -> Result<ManualCmdResult, String> {
    let clean: String = hex_payload
        .chars()
        .filter(|c| c.is_ascii_hexdigit())
        .collect();
    if !clean.len().is_multiple_of(2) {
        return Err("Hex 负载长度必须为偶数".into());
    }
    let mut pl = Vec::with_capacity(clean.len() / 2);
    for i in (0..clean.len()).step_by(2) {
        let byte = u8::from_str_radix(&clean[i..i + 2], 16).map_err(|e| e.to_string())?;
        pl.push(byte);
    }
    let rsp = state.serial.send_command(cmd, &pl, 3000).await?;
    let code = rsp.first().copied().unwrap_or(0xFF);
    let hex = rsp
        .iter()
        .map(|b| format!("{b:02X}"))
        .collect::<Vec<_>>()
        .join(" ");
    Ok(ManualCmdResult {
        status: code,
        status_name: protocol::status_name(code),
        hex,
    })
}

#[tauri::command]
fn inspect_firmware(file_path: String) -> Result<FirmwareFileMeta, String> {
    ota::inspect_firmware_file(&PathBuf::from(file_path))
}

#[tauri::command]
async fn start_ota(
    app: AppHandle,
    state: State<'_, AppState>,
    file_path: String,
    version_str: String,
) -> Result<(usize, String), String> {
    ota::run_ota_update(&app, &state.serial, &PathBuf::from(file_path), &version_str).await
}

#[tauri::command]
async fn fw_check_update(device_info: Option<DeviceInfo>) -> Result<FirmwareCheckResult, String> {
    let s = updater::load_settings();
    ota::check_firmware_update(device_info, updater::SHELL_VERSION, &s.update_base_url).await
}

#[tauri::command]
async fn fw_download_update(
    app: AppHandle,
    manifest: FirmwareManifest,
) -> Result<FirmwareFileMeta, String> {
    let s = updater::load_settings();
    let cache = updater::app_data_dir().join("firmware-cache");
    ota::download_and_verify_firmware(&app, manifest, cache, &s.update_base_url).await
}

#[tauri::command]
fn save_text_file(file_path: String, content: String) -> Result<(), String> {
    std::fs::write(file_path, content).map_err(|e| format!("保存文件失败: {e}"))
}

#[tauri::command]
fn get_app_info() -> AppRuntimeInfo {
    updater::runtime_info()
}

#[tauri::command]
fn save_app_settings(settings: AppSettings) -> Result<AppSettings, String> {
    updater::save_settings(settings)
}

#[tauri::command]
async fn check_host_update() -> Result<HostUpdateCheckResult, String> {
    let s = updater::load_settings();
    updater::check_host_update(&s.update_base_url).await
}

#[tauri::command]
async fn apply_ui_hot_update(
    app: AppHandle,
    ui: UiAssetManifest,
) -> Result<updater::UiMeta, String> {
    let s = updater::load_settings();
    updater::apply_ui_update(&app, &ui, &s.update_base_url).await
}

#[tauri::command]
async fn apply_shell_delta_update(
    app: AppHandle,
    state: State<'_, AppState>,
    shell: ShellAssetManifest,
) -> Result<String, String> {
    let s = updater::load_settings();
    let staged = updater::apply_shell_update(&app, &shell, &s.update_base_url).await?;
    let path_str = staged.to_string_lossy().into_owned();
    *state.staged_shell.lock().unwrap() = Some(staged);
    Ok(path_str)
}

#[tauri::command]
fn restart_to_apply_shell(app: AppHandle, state: State<'_, AppState>) -> Result<(), String> {
    let staged = state
        .staged_shell
        .lock()
        .unwrap()
        .take()
        .ok_or_else(|| "没有待应用的更新".to_string())?;
    updater::schedule_exe_swap_and_restart(&staged)?;
    state.serial.disconnect();
    app.exit(0);
    Ok(())
}

#[tauri::command]
fn reload_ui(app: AppHandle) -> Result<(), String> {
    let Some(win) = app.get_webview_window("main") else {
        return Err("窗口未找到".into());
    };
    let target = if updater::active_hot_ui_meta().is_some() {
        "http://ffui.localhost/index.html"
    } else {
        "http://tauri.localhost/index.html"
    };
    let url = url::Url::parse(target).map_err(|e| e.to_string())?;
    win.navigate(url).map_err(|e| e.to_string())
}

#[tauri::command]
fn rollback_ui(app: AppHandle) -> Result<(), String> {
    updater::rollback_ui()?;
    reload_ui(app)
}

#[tauri::command]
fn open_external(url: String) -> Result<(), String> {
    let safe = updater::validate_safe_url(&url, false)?;
    open::that_detached(safe).map_err(|e| format!("打开链接失败: {e}"))
}

#[tauri::command]
fn set_window_theme(app: AppHandle, theme: String) {
    if let Some(win) = app.get_webview_window("main") {
        let t = match theme.as_str() {
            "dark" => Some(tauri::Theme::Dark),
            "light" => Some(tauri::Theme::Light),
            _ => None,
        };
        let _ = win.set_theme(t);
    }
}

fn main() {
    updater::cleanup_old_exe();

    tauri::Builder::default()
        .plugin(tauri_plugin_dialog::init())
        .register_uri_scheme_protocol("ffui", |_ctx, req| {
            let (status, mime, body) = updater::serve_hot_ui(req.uri().path());
            let code = StatusCode::from_u16(status).unwrap_or(StatusCode::NOT_FOUND);
            Response::builder()
                .status(code)
                .header(CONTENT_TYPE, mime)
                .body(body)
                .unwrap()
        })
        .setup(|app| {
            let serial = SerialManager::new(app.handle().clone());
            app.manage(AppState {
                serial,
                staged_shell: Mutex::new(None),
            });

            if updater::active_hot_ui_meta().is_some() {
                if let Some(win) = app.get_webview_window("main") {
                    if let Ok(url) = url::Url::parse("http://ffui.localhost/index.html") {
                        let _ = win.navigate(url);
                    }
                }
            }
            Ok(())
        })
        .invoke_handler(tauri::generate_handler![
            list_ports,
            connect_port,
            disconnect_port,
            cmd_get_info,
            cmd_get_live,
            cmd_set_stream,
            cmd_energy_reset,
            cmd_log_info,
            cmd_download_logs,
            cmd_clear_logs,
            cmd_get_config,
            cmd_set_config,
            cmd_manual,
            inspect_firmware,
            start_ota,
            fw_check_update,
            fw_download_update,
            save_text_file,
            get_app_info,
            save_app_settings,
            check_host_update,
            apply_ui_hot_update,
            apply_shell_delta_update,
            restart_to_apply_shell,
            reload_ui,
            rollback_ui,
            open_external,
            set_window_theme,
        ])
        .build(tauri::generate_context!())
        .expect("error building tauri app")
        .run(|app, event| {
            if matches!(event, tauri::RunEvent::Exit) {
                let state = app.state::<AppState>();
                state.serial.disconnect();
            }
        });
}
