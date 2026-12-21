use futures_util::StreamExt;
use qbsdiff::Bspatch;
use serde::{Deserialize, Serialize};
use sha2::{Digest, Sha256};
use std::collections::HashMap;
use std::fs;
use std::io;
use std::path::{Component, Path, PathBuf};
use std::time::Duration;
use tauri::{AppHandle, Emitter};
use url::Url;

pub const DEFAULT_REPO: &str = "HHU-FutureFlow/FF-PowerMeter";
pub const SHELL_VERSION: &str = env!("CARGO_PKG_VERSION");
const MAX_UI_ZIP_BYTES: usize = 8 * 1024 * 1024;
const MAX_SHELL_BYTES: usize = 32 * 1024 * 1024;

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct AppSettings {
    #[serde(default = "default_true")]
    pub auto_check_updates: bool,
    #[serde(default)]
    pub update_base_url: String,
}

fn default_true() -> bool {
    true
}

impl Default for AppSettings {
    fn default() -> Self {
        Self {
            auto_check_updates: true,
            update_base_url: String::new(),
        }
    }
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct UiMeta {
    pub version: String,
    pub min_shell_version: String,
    pub sha256: String,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct UiAssetManifest {
    pub version: String,
    pub min_shell_version: String,
    pub file: String,
    pub size: usize,
    pub sha256: String,
    pub url: String,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct PatchEntry {
    pub file: String,
    pub size: usize,
    pub sha256: String,
    pub url: String,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct ShellAssetManifest {
    pub version: String,
    pub file: String,
    pub size: usize,
    pub sha256: String,
    pub url: String,
    #[serde(default)]
    pub patches: HashMap<String, PatchEntry>,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct HostManifest {
    pub schema_version: u32,
    #[serde(default)]
    pub release_date: String,
    pub notes_url: String,
    #[serde(default)]
    pub release_notes: String,
    #[serde(default)]
    pub ui: Option<UiAssetManifest>,
    #[serde(default)]
    pub shell: Option<ShellAssetManifest>,
}

#[derive(Debug, Clone, Serialize)]
#[serde(rename_all = "camelCase")]
pub struct AppRuntimeInfo {
    pub shell_version: String,
    pub ui_version: String,
    pub ui_source: &'static str,
    pub platform: &'static str,
    pub arch: &'static str,
    pub data_dir: String,
    pub settings: AppSettings,
}

#[derive(Debug, Clone, Serialize)]
#[serde(rename_all = "camelCase")]
pub struct HostUpdateCheckResult {
    pub kind: &'static str, // "up-to-date" | "ui" | "shell"
    pub current_shell: String,
    pub current_ui: String,
    pub target_version: String,
    pub download_size: usize,
    pub is_delta_patch: bool,
    pub release_notes: String,
    pub notes_url: String,
    pub manifest: HostManifest,
}

#[derive(Debug, Clone, Serialize)]
#[serde(rename_all = "camelCase")]
pub struct HostUpdateProgress {
    pub stage: &'static str, // "downloading" | "verifying" | "patching" | "ready"
    pub pct: u8,
    pub received: usize,
    pub total: usize,
    pub message: String,
}

pub fn app_data_dir() -> PathBuf {
    let base = std::env::var_os("LOCALAPPDATA")
        .map(PathBuf::from)
        .unwrap_or_else(std::env::temp_dir);
    base.join("FF-PowerMeter")
}

pub fn ui_root_dir() -> PathBuf {
    app_data_dir().join("ui")
}

pub fn ui_active_dir() -> PathBuf {
    ui_root_dir().join("active")
}

pub fn settings_path() -> PathBuf {
    app_data_dir().join("settings.json")
}

pub fn cleanup_old_exe() {
    if let Ok(exe) = std::env::current_exe() {
        let old = exe.with_extension("exe.old");
        if old.exists() {
            let _ = fs::remove_file(old);
        }
    }
}

pub fn load_settings() -> AppSettings {
    let path = settings_path();
    let Ok(text) = fs::read_to_string(path) else {
        return AppSettings::default();
    };
    let mut cfg: AppSettings = serde_json::from_str(&text).unwrap_or_default();
    if validate_safe_url(&cfg.update_base_url, true).is_err() {
        cfg.update_base_url.clear();
    }
    cfg
}

pub fn save_settings(partial: AppSettings) -> Result<AppSettings, String> {
    let cleaned = validate_safe_url(&partial.update_base_url, true)?;
    let next = AppSettings {
        auto_check_updates: partial.auto_check_updates,
        update_base_url: cleaned,
    };
    let dir = app_data_dir();
    fs::create_dir_all(&dir).map_err(|e| format!("创建配置目录失败: {e}"))?;
    let json = serde_json::to_string_pretty(&next).map_err(|e| e.to_string())?;
    fs::write(settings_path(), format!("{json}\n")).map_err(|e| format!("保存配置失败: {e}"))?;
    Ok(next)
}

pub fn parse_semver(raw: &str) -> Option<(u32, u32, u32)> {
    let s = raw.trim().trim_start_matches(['v', 'V']);
    let mut parts = s.split('.');
    let maj = parts.next()?.parse::<u32>().ok()?;
    let min = parts.next()?.parse::<u32>().ok()?;
    let pat = parts.next().unwrap_or("0").parse::<u32>().ok()?;
    if parts.next().is_some() {
        return None;
    }
    Some((maj, min, pat))
}

pub fn normalize_semver(raw: &str) -> Option<String> {
    let (a, b, c) = parse_semver(raw)?;
    Some(format!("{a}.{b}.{c}"))
}

pub fn compare_semver(a: &str, b: &str) -> Result<i32, String> {
    let pa = parse_semver(a).ok_or_else(|| format!("无效版本号: {a}"))?;
    let pb = parse_semver(b).ok_or_else(|| format!("无效版本号: {b}"))?;
    Ok(match pa.cmp(&pb) {
        std::cmp::Ordering::Less => -1,
        std::cmp::Ordering::Equal => 0,
        std::cmp::Ordering::Greater => 1,
    })
}

pub fn validate_safe_url(url_str: &str, allow_empty: bool) -> Result<String, String> {
    let trimmed = url_str.trim();
    if trimmed.is_empty() {
        if allow_empty {
            return Ok(String::new());
        }
        return Err("URL 不能为空".into());
    }
    let parsed = Url::parse(trimmed).map_err(|_| format!("URL 格式无效: {trimmed}"))?;
    let is_local_http = parsed.scheme() == "http"
        && matches!(parsed.host_str(), Some("localhost" | "127.0.0.1"));
    if parsed.scheme() != "https" && !is_local_http {
        return Err("仅允许 https://（或本地调试 http://localhost）".into());
    }
    Ok(trimmed.trim_end_matches('/').to_string())
}

pub fn get_download_base_url(update_base_url: &str) -> Result<String, String> {
    let custom = validate_safe_url(update_base_url, true)?;
    if !custom.is_empty() {
        return Ok(custom);
    }
    Ok(format!(
        "https://github.com/{DEFAULT_REPO}/releases/latest/download"
    ))
}

pub fn resolve_asset_url(
    file: &str,
    default_url: &str,
    update_base_url: &str,
) -> Result<String, String> {
    let custom = validate_safe_url(update_base_url, true)?;
    if !custom.is_empty() {
        let base_name = Path::new(file)
            .file_name()
            .and_then(|n| n.to_str())
            .ok_or_else(|| "无效文件名".to_string())?;
        return Ok(format!("{custom}/{base_name}"));
    }
    validate_safe_url(default_url, false)
}

pub fn active_hot_ui_meta() -> Option<UiMeta> {
    let active = ui_active_dir();
    if !active.join("index.html").is_file() {
        return None;
    }
    let raw = fs::read_to_string(active.join("meta.json")).ok()?;
    let meta: UiMeta = serde_json::from_str(&raw).ok()?;
    if compare_semver(SHELL_VERSION, &meta.min_shell_version).unwrap_or(-1) < 0 {
        return None;
    }
    if compare_semver(&meta.version, SHELL_VERSION).unwrap_or(-1) < 0 {
        return None;
    }
    Some(meta)
}

pub fn runtime_info() -> AppRuntimeInfo {
    let (ui_version, ui_source) = match active_hot_ui_meta() {
        Some(m) => (m.version, "hot-bundle"),
        None => (SHELL_VERSION.to_string(), "embedded"),
    };
    AppRuntimeInfo {
        shell_version: SHELL_VERSION.to_string(),
        ui_version,
        ui_source,
        platform: std::env::consts::OS,
        arch: std::env::consts::ARCH,
        data_dir: app_data_dir().to_string_lossy().into_owned(),
        settings: load_settings(),
    }
}

pub fn serve_hot_ui(path: &str) -> (u16, String, Vec<u8>) {
    let clean = path.trim_start_matches('/');
    let rel = if clean.is_empty() { "index.html" } else { clean };
    let rel_path = Path::new(rel);
    if rel_path.components().any(|c| !matches!(c, Component::Normal(_))) {
        return (403, "text/plain".into(), b"forbidden".to_vec());
    }
    let target = ui_active_dir().join(rel_path);
    match fs::read(&target) {
        Ok(bytes) => {
            let mime = mime_guess::from_path(&target)
                .first_or_octet_stream()
                .to_string();
            (200, mime, bytes)
        }
        Err(_) => (404, "text/plain".into(), b"not found".to_vec()),
    }
}

pub fn rollback_ui() -> Result<(), String> {
    let active = ui_active_dir();
    if active.exists() {
        fs::remove_dir_all(&active).map_err(|e| format!("清理热更新失败: {e}"))?;
    }
    Ok(())
}

pub async fn check_host_update(update_base_url: &str) -> Result<HostUpdateCheckResult, String> {
    let base = get_download_base_url(update_base_url)?;
    let url = format!("{base}/host-manifest.json");
    let client = reqwest::Client::builder()
        .timeout(Duration::from_secs(10))
        .build()
        .map_err(|e| format!("网络初始化失败: {e}"))?;
    let manifest: HostManifest = client
        .get(&url)
        .header("Accept", "application/json")
        .header("Cache-Control", "no-cache")
        .send()
        .await
        .map_err(|e| format!("检查更新失败: {e}"))?
        .error_for_status()
        .map_err(|e| format!("检查更新失败: {e}"))?
        .json()
        .await
        .map_err(|e| format!("更新清单解析失败: {e}"))?;

    if manifest.schema_version != 1 {
        return Err(format!("不支持的清单版本: {}", manifest.schema_version));
    }
    validate_safe_url(&manifest.notes_url, false)?;

    let info = runtime_info();

    // Prefer Layer 1 (tiny UI hot bundle) when shell version is compatible
    if let Some(ref ui) = manifest.ui {
        let ui_newer = compare_semver(&ui.version, &info.ui_version).unwrap_or(0) > 0;
        let shell_ok = compare_semver(SHELL_VERSION, &ui.min_shell_version).unwrap_or(-1) >= 0;
        if ui_newer && shell_ok {
            return Ok(HostUpdateCheckResult {
                kind: "ui",
                current_shell: info.shell_version,
                current_ui: info.ui_version,
                target_version: ui.version.clone(),
                download_size: ui.size,
                is_delta_patch: true,
                release_notes: manifest.release_notes.clone(),
                notes_url: manifest.notes_url.clone(),
                manifest,
            });
        }
    }

    // Fall back to Layer 2 (native shell binary delta patch or standalone exe)
    if let Some(ref shell) = manifest.shell {
        if compare_semver(&shell.version, SHELL_VERSION).unwrap_or(0) > 0 {
            let patch = shell.patches.get(SHELL_VERSION);
            let (dl_size, is_delta) = match patch {
                Some(p) => (p.size, true),
                None => (shell.size, false),
            };
            return Ok(HostUpdateCheckResult {
                kind: "shell",
                current_shell: info.shell_version,
                current_ui: info.ui_version,
                target_version: shell.version.clone(),
                download_size: dl_size,
                is_delta_patch: is_delta,
                release_notes: manifest.release_notes.clone(),
                notes_url: manifest.notes_url.clone(),
                manifest,
            });
        }
    }

    Ok(HostUpdateCheckResult {
        kind: "up-to-date",
        current_shell: info.shell_version,
        current_ui: info.ui_version,
        target_version: SHELL_VERSION.to_string(),
        download_size: 0,
        is_delta_patch: false,
        release_notes: manifest.release_notes.clone(),
        notes_url: manifest.notes_url.clone(),
        manifest,
    })
}

async fn download_bytes(
    app: &AppHandle,
    url: &str,
    max_bytes: usize,
    expected_size: usize,
    label: &str,
) -> Result<Vec<u8>, String> {
    let client = reqwest::Client::builder()
        .timeout(Duration::from_secs(60))
        .build()
        .map_err(|e| format!("网络初始化失败: {e}"))?;
    let resp = client
        .get(url)
        .send()
        .await
        .map_err(|e| format!("下载失败: {e}"))?
        .error_for_status()
        .map_err(|e| format!("下载失败: {e}"))?;

    let total = resp.content_length().unwrap_or(expected_size as u64) as usize;
    if total > max_bytes {
        return Err("远端更新包过大".into());
    }

    let mut stream = resp.bytes_stream();
    let mut buf = Vec::with_capacity(expected_size.min(max_bytes));
    while let Some(item) = stream.next().await {
        let part = item.map_err(|e| format!("下载中断: {e}"))?;
        if buf.len() + part.len() > max_bytes {
            return Err("下载数据超过限制".into());
        }
        buf.extend_from_slice(&part);
        let pct = ((buf.len() as f64 / total.max(1) as f64) * 100.0)
            .round()
            .clamp(0.0, 100.0) as u8;
        let _ = app.emit(
            "host-update:progress",
            HostUpdateProgress {
                stage: "downloading",
                pct,
                received: buf.len(),
                total,
                message: format!("{label} {pct}%"),
            },
        );
    }
    Ok(buf)
}

pub async fn apply_ui_update(
    app: &AppHandle,
    ui: &UiAssetManifest,
    update_base_url: &str,
) -> Result<UiMeta, String> {
    if compare_semver(SHELL_VERSION, &ui.min_shell_version)? < 0 {
        return Err(format!("需要新版壳程序 >= v{}", ui.min_shell_version));
    }
    let url = resolve_asset_url(&ui.file, &ui.url, update_base_url)?;
    let bytes = download_bytes(app, &url, MAX_UI_ZIP_BYTES, ui.size, "下载界面包").await?;

    let _ = app.emit(
        "host-update:progress",
        HostUpdateProgress {
            stage: "verifying",
            pct: 100,
            received: bytes.len(),
            total: bytes.len(),
            message: "校验并解压界面包...".into(),
        },
    );

    let sha = format!("{:x}", Sha256::digest(&bytes));
    if sha != ui.sha256.to_lowercase() {
        return Err("界面包 SHA256 校验失败".into());
    }

    let root = ui_root_dir();
    let staging = root.join("staging");
    let active = root.join("active");
    let prev = root.join("prev");

    if staging.exists() {
        let _ = fs::remove_dir_all(&staging);
    }
    fs::create_dir_all(&staging).map_err(|e| format!("创建临时目录失败: {e}"))?;

    let cursor = io::Cursor::new(bytes);
    let mut archive = zip::ZipArchive::new(cursor).map_err(|e| format!("解压失败: {e}"))?;
    for i in 0..archive.len() {
        let mut entry = archive.by_index(i).map_err(|e| format!("读取压缩项失败: {e}"))?;
        let Some(rel) = entry.enclosed_name().map(PathBuf::from) else {
            continue;
        };
        let dest = staging.join(rel);
        if entry.is_dir() {
            fs::create_dir_all(&dest).map_err(|e| format!("创建目录失败: {e}"))?;
        } else {
            if let Some(p) = dest.parent() {
                fs::create_dir_all(p).map_err(|e| format!("创建目录失败: {e}"))?;
            }
            let mut out = fs::File::create(&dest).map_err(|e| format!("写入文件失败: {e}"))?;
            io::copy(&mut entry, &mut out).map_err(|e| format!("写入文件失败: {e}"))?;
        }
    }

    if !staging.join("index.html").is_file() {
        let _ = fs::remove_dir_all(&staging);
        return Err("界面包缺少 index.html".into());
    }

    let meta = UiMeta {
        version: ui.version.clone(),
        min_shell_version: ui.min_shell_version.clone(),
        sha256: sha,
    };
    let meta_json = serde_json::to_string_pretty(&meta).map_err(|e| e.to_string())?;
    fs::write(staging.join("meta.json"), meta_json).map_err(|e| format!("写入版本信息失败: {e}"))?;

    if prev.exists() {
        let _ = fs::remove_dir_all(&prev);
    }
    if active.exists() {
        fs::rename(&active, &prev).map_err(|e| format!("备份旧界面失败: {e}"))?;
    }
    if let Err(e) = fs::rename(&staging, &active) {
        if prev.exists() {
            let _ = fs::rename(&prev, &active);
        }
        return Err(format!("激活新界面失败: {e}"));
    }

    let _ = app.emit(
        "host-update:progress",
        HostUpdateProgress {
            stage: "ready",
            pct: 100,
            received: ui.size,
            total: ui.size,
            message: format!("界面已更新至 v{}，点击重载生效", ui.version),
        },
    );

    Ok(meta)
}

pub async fn apply_shell_update(
    app: &AppHandle,
    shell: &ShellAssetManifest,
    update_base_url: &str,
) -> Result<PathBuf, String> {
    let exe_path = std::env::current_exe().map_err(|e| format!("定位当前程序失败: {e}"))?;

    let new_bytes = if let Some(patch) = shell.patches.get(SHELL_VERSION) {
        let url = resolve_asset_url(&patch.file, &patch.url, update_base_url)?;
        let patch_bytes =
            download_bytes(app, &url, MAX_SHELL_BYTES, patch.size, "下载增量补丁").await?;
        let patch_sha = format!("{:x}", Sha256::digest(&patch_bytes));
        if patch_sha != patch.sha256.to_lowercase() {
            return Err("补丁 SHA256 校验失败".into());
        }
        let _ = app.emit(
            "host-update:progress",
            HostUpdateProgress {
                stage: "patching",
                pct: 100,
                received: patch_bytes.len(),
                total: patch_bytes.len(),
                message: "正在应用增量补丁...".into(),
            },
        );
        let current_bytes =
            fs::read(&exe_path).map_err(|e| format!("读取当前程序失败: {e}"))?;
        let patcher = Bspatch::new(&patch_bytes).map_err(|e| format!("解析补丁失败: {e}"))?;
        let mut out = Vec::with_capacity(shell.size);
        patcher
            .apply(&current_bytes, &mut out)
            .map_err(|e| format!("应用补丁失败: {e}"))?;
        out
    } else {
        let url = resolve_asset_url(&shell.file, &shell.url, update_base_url)?;
        download_bytes(app, &url, MAX_SHELL_BYTES, shell.size, "下载主程序").await?
    };

    let sha = format!("{:x}", Sha256::digest(&new_bytes));
    if sha != shell.sha256.to_lowercase() {
        return Err("新程序 SHA256 校验失败".into());
    }

    let staged = exe_path.with_extension("exe.new");
    fs::write(&staged, &new_bytes).map_err(|e| format!("写入更新文件失败: {e}"))?;

    let _ = app.emit(
        "host-update:progress",
        HostUpdateProgress {
            stage: "ready",
            pct: 100,
            received: new_bytes.len(),
            total: new_bytes.len(),
            message: format!("v{} 已就绪，重启即可完成更新", shell.version),
        },
    );

    Ok(staged)
}

#[cfg(windows)]
pub fn schedule_exe_swap_and_restart(staged_exe: &Path) -> Result<(), String> {
    use std::os::windows::process::CommandExt;
    const CREATE_NO_WINDOW: u32 = 0x0800_0000;

    let current_exe = std::env::current_exe().map_err(|e| format!("定位程序失败: {e}"))?;
    let old_exe = current_exe.with_extension("exe.old");
    let pid = std::process::id();

    let script = format!(
        "Start-Sleep -Milliseconds 300; \
         for ($i=0; $i -lt 40; $i++) {{ if (-not (Get-Process -Id {pid} -ErrorAction SilentlyContinue)) {{ break }}; Start-Sleep -Milliseconds 100 }}; \
         if (Test-Path '{old}') {{ Remove-Item -Force '{old}' -ErrorAction SilentlyContinue }}; \
         Move-Item -Force '{cur}' '{old}'; \
         Move-Item -Force '{new}' '{cur}'; \
         Start-Process '{cur}'",
        pid = pid,
        old = old_exe.display().to_string().replace('\'', "''"),
        cur = current_exe.display().to_string().replace('\'', "''"),
        new = staged_exe.display().to_string().replace('\'', "''"),
    );

    std::process::Command::new("powershell")
        .args(["-NoProfile", "-WindowStyle", "Hidden", "-Command", &script])
        .creation_flags(CREATE_NO_WINDOW)
        .spawn()
        .map_err(|e| format!("启动更新助手失败: {e}"))?;
    Ok(())
}

#[cfg(not(windows))]
pub fn schedule_exe_swap_and_restart(_staged_exe: &Path) -> Result<(), String> {
    Err("仅支持 Windows 自动替换".into())
}

#[cfg(test)]
pub fn apply_patch_in_memory_check(old: &[u8], patch: &[u8]) -> Result<Vec<u8>, String> {
    use std::io::Read;
    let mut buf = Vec::new();
    Bspatch::new(patch)
        .map_err(|e| e.to_string())?
        .apply(old, &mut buf)
        .map_err(|e| e.to_string())?;
    let mut reader = io::Cursor::new(buf);
    let mut out = Vec::new();
    reader.read_to_end(&mut out).map_err(|e| e.to_string())?;
    Ok(out)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn semver_ordering() {
        assert_eq!(compare_semver("1.2.0", "1.1.9").unwrap(), 1);
        assert_eq!(compare_semver("v1.2.0", "1.2.0").unwrap(), 0);
        assert_eq!(compare_semver("1.2.0", "1.3.0").unwrap(), -1);
    }

    #[test]
    fn safe_url_validation() {
        assert!(validate_safe_url("https://example.com/a/", false).is_ok());
        assert!(validate_safe_url("http://127.0.0.1:8080/x", false).is_ok());
        assert!(validate_safe_url("http://evil.com/x", false).is_err());
        assert!(validate_safe_url("javascript:alert(1)", false).is_err());
        assert!(validate_safe_url("", true).is_ok());
    }

    #[test]
    fn bsdiff_patch_roundtrip() {
        use qbsdiff::Bsdiff;
        let old: Vec<u8> = (0..16384).map(|i| (i * 31 % 251) as u8).collect();
        let mut new = old.clone();
        new[100..120].fill(0xAA);
        new.extend_from_slice(b"FF-PowerMeter-v1.2.1");
        let mut patch = Vec::new();
        Bsdiff::new(&old, &new)
            .compare(io::Cursor::new(&mut patch))
            .unwrap();
        let rebuilt = apply_patch_in_memory_check(&old, &patch).unwrap();
        assert_eq!(rebuilt, new);
        assert!(patch.len() < 1024);
    }
}
