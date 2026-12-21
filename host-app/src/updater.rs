use crate::http;
use qbsdiff::Bspatch;
use serde::{Deserialize, Serialize};
use sha2::{Digest, Sha256};
use std::collections::HashMap;
use std::fs;
use std::path::{Path, PathBuf};

pub const DEFAULT_REPO: &str = "HHU-FutureFlow/FF-PowerMeter";
pub const SHELL_VERSION: &str = env!("CARGO_PKG_VERSION");
const MAX_SHELL_BYTES: usize = 16 * 1024 * 1024;

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct AppSettings {
    #[serde(default = "default_true")]
    pub auto_check_updates: bool,
    #[serde(default)]
    pub update_base_url: String,
    #[serde(default)]
    pub dark_mode: Option<bool>,
    #[serde(default)]
    pub hardware_render: bool,
    #[serde(default)]
    pub migrated_from_legacy: bool,
}

fn default_true() -> bool {
    true
}

impl Default for AppSettings {
    fn default() -> Self {
        Self {
            auto_check_updates: true,
            update_base_url: String::new(),
            dark_mode: None,
            hardware_render: false,
            migrated_from_legacy: false,
        }
    }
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
    pub shell: Option<ShellAssetManifest>,
}

#[derive(Debug, Clone)]
pub struct HostUpdateCheckResult {
    pub up_to_date: bool,
    pub target_version: String,
    pub download_size: usize,
    pub is_delta_patch: bool,
    pub notes_url: String,
    pub release_notes: String,
    pub shell: Option<ShellAssetManifest>,
}

pub fn app_data_dir() -> PathBuf {
    let base = std::env::var_os("LOCALAPPDATA")
        .map(PathBuf::from)
        .unwrap_or_else(std::env::temp_dir);
    base.join("FF-PowerMeter")
}

pub fn legacy_electron_settings_path() -> PathBuf {
    let base = std::env::var_os("APPDATA")
        .map(PathBuf::from)
        .unwrap_or_else(std::env::temp_dir);
    base.join("FF-PowerMeter").join("app-settings.json")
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
    if let Ok(text) = fs::read_to_string(&path) {
        let mut cfg: AppSettings = serde_json::from_str(&text).unwrap_or_default();
        if http::validate_safe_url(&cfg.update_base_url, true).is_err() {
            cfg.update_base_url.clear();
        }
        return cfg;
    }

    // One-time seamless migration from v1.2.0 Electron settings (%APPDATA%\FF-PowerMeter\app-settings.json)
    let legacy = legacy_electron_settings_path();
    if let Ok(text) = fs::read_to_string(&legacy) {
        #[derive(Deserialize)]
        #[serde(rename_all = "camelCase")]
        struct LegacyCfg {
            #[serde(default = "default_true")]
            auto_check_updates: bool,
            #[serde(default)]
            update_base_url: String,
        }
        if let Ok(old) = serde_json::from_str::<LegacyCfg>(&text) {
            let clean_url = http::validate_safe_url(&old.update_base_url, true).unwrap_or_default();
            let migrated = AppSettings {
                auto_check_updates: old.auto_check_updates,
                update_base_url: clean_url,
                dark_mode: None,
                hardware_render: false,
                migrated_from_legacy: true,
            };
            let _ = save_settings(&migrated);
            return migrated;
        }
    }

    AppSettings::default()
}

pub fn save_settings(cfg: &AppSettings) -> Result<(), String> {
    let clean_url = http::validate_safe_url(&cfg.update_base_url, true)?;
    let normalized = AppSettings {
        update_base_url: clean_url,
        ..cfg.clone()
    };
    let dir = app_data_dir();
    fs::create_dir_all(&dir).map_err(|e| format!("创建配置目录失败: {e}"))?;
    let json = serde_json::to_string_pretty(&normalized).map_err(|e| e.to_string())?;
    fs::write(settings_path(), format!("{json}\n")).map_err(|e| format!("保存配置失败: {e}"))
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

pub fn get_download_base_url(update_base_url: &str) -> Result<String, String> {
    let custom = http::validate_safe_url(update_base_url, true)?;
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
    let custom = http::validate_safe_url(update_base_url, true)?;
    if !custom.is_empty() {
        let base_name = Path::new(file)
            .file_name()
            .and_then(|n| n.to_str())
            .ok_or_else(|| "无效文件名".to_string())?;
        return Ok(format!("{custom}/{base_name}"));
    }
    http::validate_safe_url(default_url, false)
}

fn strip_html_block(input: &str, tag: &str) -> String {
    let open = format!("<{tag}");
    let close = format!("</{tag}>");
    let lower = input.to_ascii_lowercase();
    let mut out = String::with_capacity(input.len());
    let mut pos = 0;
    while pos < input.len() {
        let Some(rel) = lower[pos..].find(&open) else {
            out.push_str(&input[pos..]);
            break;
        };
        let start = pos + rel;
        let after = start + open.len();
        let valid_boundary = lower.as_bytes().get(after).is_some_and(|b| {
            matches!(b, b'>' | b' ' | b'\t' | b'\r' | b'\n' | b'/')
        });
        if !valid_boundary {
            out.push_str(&input[pos..after]);
            pos = after;
            continue;
        }
        out.push_str(&input[pos..start]);
        if let Some(end_rel) = lower[after..].find(&close) {
            pos = after + end_rel + close.len();
        } else {
            break;
        }
    }
    out
}

fn decode_html_entities(input: &str) -> String {
    let mut out = String::with_capacity(input.len());
    let bytes = input.as_bytes();
    let mut i = 0;
    while i < bytes.len() {
        if bytes[i] == b'&' {
            if let Some(semi_rel) = input[i..].find(';') {
                if semi_rel <= 12 {
                    let ent = &input[i + 1..i + semi_rel];
                    let decoded = match ent {
                        "amp" => Some("&".to_string()),
                        "lt" => Some("<".to_string()),
                        "gt" => Some(">".to_string()),
                        "quot" => Some("\"".to_string()),
                        "apos" | "#39" | "#x27" | "#X27" => Some("'".to_string()),
                        "nbsp" => Some(" ".to_string()),
                        "ndash" => Some("–".to_string()),
                        "mdash" => Some("—".to_string()),
                        "hellip" => Some("…".to_string()),
                        s if s.starts_with("#x") || s.starts_with("#X") => {
                            u32::from_str_radix(&s[2..], 16)
                                .ok()
                                .and_then(char::from_u32)
                                .map(|c| c.to_string())
                        }
                        s if s.starts_with('#') => s[1..]
                            .parse::<u32>()
                            .ok()
                            .and_then(char::from_u32)
                            .map(|c| c.to_string()),
                        _ => None,
                    };
                    if let Some(ch) = decoded {
                        out.push_str(&ch);
                        i += semi_rel + 1;
                        continue;
                    }
                }
            }
        }
        let ch = input[i..].chars().next().unwrap();
        out.push(ch);
        i += ch.len_utf8();
    }
    out
}

/// Convert HTML or raw release notes text into clean, readable plain text.
pub fn format_release_notes(raw: &str) -> String {
    let trimmed = raw.strip_prefix('\u{feff}').unwrap_or(raw).trim();
    if trimmed.is_empty() {
        return String::new();
    }
    let normalized = trimmed.replace("\r\n", "\n").replace('\r', "\n");
    let no_scripts = strip_html_block(&normalized, "script");
    let no_styles = strip_html_block(&no_scripts, "style");

    let mut plain = String::with_capacity(no_styles.len());
    let chars: Vec<(usize, char)> = no_styles.char_indices().collect();
    let mut i = 0;
    while i < chars.len() {
        let (byte_idx, ch) = chars[i];
        if ch == '<' {
            let next_ok = chars
                .get(i + 1)
                .is_some_and(|(_, c)| c.is_ascii_alphabetic() || *c == '/' || *c == '!' || *c == '?');
            if next_ok {
                if let Some(end_off) = no_styles[byte_idx..].find('>') {
                    let tag_raw = &no_styles[byte_idx + 1..byte_idx + end_off];
                    let tag_clean = tag_raw.trim().trim_end_matches('/').trim();
                    let is_close = tag_clean.starts_with('/');
                    let name = tag_clean
                        .trim_start_matches('/')
                        .split(|c: char| c.is_ascii_whitespace() || c == '/')
                        .next()
                        .unwrap_or("")
                        .to_ascii_lowercase();
                    match name.as_str() {
                        "br" => plain.push('\n'),
                        "li" if !is_close => plain.push_str("\n• "),
                        "p" | "div" | "tr" | "h1" | "h2" | "h3" | "h4" | "h5" | "h6"
                        | "ul" | "ol" | "pre" | "blockquote" | "hr" => plain.push('\n'),
                        "li" if is_close => plain.push('\n'),
                        _ => {}
                    }
                    let target_byte = byte_idx + end_off + 1;
                    while i < chars.len() && chars[i].0 < target_byte {
                        i += 1;
                    }
                    continue;
                }
            }
        }
        plain.push(ch);
        i += 1;
    }

    let decoded = decode_html_entities(&plain);
    let mut lines: Vec<String> = Vec::new();
    let mut blank_run = 0usize;
    for line in decoded.lines() {
        let t = line.trim();
        if t.is_empty() {
            blank_run += 1;
            if blank_run == 1 && !lines.is_empty() {
                lines.push(String::new());
            }
            continue;
        }
        blank_run = 0;
        let cleaned = if t == "•" {
            continue;
        } else {
            t.to_string()
        };
        lines.push(cleaned);
    }
    while lines.last().is_some_and(|l| l.is_empty()) {
        lines.pop();
    }
    lines.join("\n")
}

pub fn check_host_update(update_base_url: &str) -> Result<HostUpdateCheckResult, String> {
    let base = get_download_base_url(update_base_url)?;
    let url = format!("{base}/host-manifest.json");
    let text = http::get_text(&url, 10_000)?;
    if http::looks_like_html(&text) {
        return Err("服务器返回了网页而非更新清单，请检查更新源或网络设置".into());
    }
    let manifest: HostManifest =
        serde_json::from_str(&text).map_err(|e| format!("更新清单解析失败: {e}"))?;
    if manifest.schema_version != 1 {
        return Err(format!("不支持的清单版本: {}", manifest.schema_version));
    }
    http::validate_safe_url(&manifest.notes_url, false)?;
    let release_notes = format_release_notes(&manifest.release_notes);

    if let Some(shell) = manifest.shell {
        if compare_semver(&shell.version, SHELL_VERSION).unwrap_or(0) > 0 {
            let (dl, delta) = match shell.patches.get(SHELL_VERSION) {
                Some(p) => (p.size, true),
                None => (shell.size, false),
            };
            return Ok(HostUpdateCheckResult {
                up_to_date: false,
                target_version: shell.version.clone(),
                download_size: dl,
                is_delta_patch: delta,
                notes_url: manifest.notes_url,
                release_notes,
                shell: Some(shell),
            });
        }
    }

    Ok(HostUpdateCheckResult {
        up_to_date: true,
        target_version: SHELL_VERSION.to_string(),
        download_size: 0,
        is_delta_patch: false,
        notes_url: manifest.notes_url,
        release_notes,
        shell: None,
    })
}

pub fn apply_shell_update<F>(
    shell: &ShellAssetManifest,
    update_base_url: &str,
    mut on_progress: F,
) -> Result<PathBuf, String>
where
    F: FnMut(u8, String),
{
    let exe_path = std::env::current_exe().map_err(|e| format!("定位当前程序失败: {e}"))?;
    let new_bytes = if let Some(patch) = shell.patches.get(SHELL_VERSION) {
        let url = resolve_asset_url(&patch.file, &patch.url, update_base_url)?;
        let patch_bytes = http::get_bytes(&url, MAX_SHELL_BYTES, 60_000, |got, total| {
            let pct = ((got as f64 / total.max(1) as f64) * 100.0).round() as u8;
            on_progress(pct, format!("下载增量补丁 {pct}%"));
        })?;
        let sha = format!("{:x}", Sha256::digest(&patch_bytes));
        if sha != patch.sha256.to_lowercase() {
            return Err("补丁 SHA256 校验失败".into());
        }
        on_progress(100, "应用增量补丁...".into());
        let current_bytes = fs::read(&exe_path).map_err(|e| format!("读取当前程序失败: {e}"))?;
        let mut out = Vec::with_capacity(shell.size);
        Bspatch::new(&patch_bytes)
            .map_err(|e| format!("解析补丁失败: {e}"))?
            .apply(&current_bytes, &mut out)
            .map_err(|e| format!("应用补丁失败: {e}"))?;
        out
    } else {
        let url = resolve_asset_url(&shell.file, &shell.url, update_base_url)?;
        http::get_bytes(&url, MAX_SHELL_BYTES, 60_000, |got, total| {
            let pct = ((got as f64 / total.max(1) as f64) * 100.0).round() as u8;
            on_progress(pct, format!("下载更新 {pct}%"));
        })?
    };

    let sha = format!("{:x}", Sha256::digest(&new_bytes));
    if sha != shell.sha256.to_lowercase() {
        return Err("新程序 SHA256 校验失败".into());
    }
    let staged = exe_path.with_extension("exe.new");
    fs::write(&staged, &new_bytes).map_err(|e| format!("写入更新失败: {e}"))?;
    on_progress(100, format!("v{} 已就绪，重启即可生效", shell.version));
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
        "Start-Sleep -Milliseconds 250; \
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

#[cfg(test)]
mod tests {
    use super::*;
    use std::io;

    #[test]
    fn semver_ordering() {
        assert_eq!(compare_semver("1.2.0", "1.1.9").unwrap(), 1);
        assert_eq!(compare_semver("v1.2.0", "1.2.0").unwrap(), 0);
        assert_eq!(compare_semver("1.2.0", "1.3.0").unwrap(), -1);
    }

    #[test]
    fn safe_url_validation() {
        assert!(http::validate_safe_url("https://example.com/a/", false).is_ok());
        assert!(http::validate_safe_url("http://127.0.0.1:8080/x", false).is_ok());
        assert!(http::validate_safe_url("http://evil.com/x", false).is_err());
        assert!(http::validate_safe_url("javascript:alert(1)", false).is_err());
        assert!(http::validate_safe_url("", true).is_ok());
    }

    #[test]
    fn format_release_notes_strips_html_and_entities() {
        let html = "<h2>更新内容</h2><script>alert(1)</script><p>修复 &amp; 优化 &lt;OTA&gt;</p><ul><li>支持增量补丁</li><li>大小 &lt; 60 KB &nbsp;&#x27;OK&#x27;</li></ul>";
        let got = format_release_notes(html);
        assert!(!got.contains("<h2"));
        assert!(!got.contains("<p>"));
        assert!(!got.contains("<script"));
        assert!(!got.contains("alert(1)"));
        assert!(got.contains("更新内容"));
        assert!(got.contains("修复 & 优化 <OTA>"));
        assert!(got.contains("• 支持增量补丁"));
        assert!(got.contains("• 大小 < 60 KB  'OK'"));
    }

    #[test]
    fn format_release_notes_preserves_plain_text_and_angles() {
        let raw = "### Fixed\n- 固件体积 <= 60 KB\n- 电压范围 0 < U < 34V\n";
        let got = format_release_notes(raw);
        assert_eq!(got, "### Fixed\n- 固件体积 <= 60 KB\n- 电压范围 0 < U < 34V");
    }

    #[test]
    fn looks_like_html_detects_web_pages() {
        assert!(http::looks_like_html("<!DOCTYPE html><html><body>404</body></html>"));
        assert!(http::looks_like_html("\u{feff}  <html><head></head></html>"));
        assert!(!http::looks_like_html(r#"{"schemaVersion":1}"#));
    }

    #[test]
    fn bsdiff_patch_roundtrip() {
        use qbsdiff::Bsdiff;
        let old: Vec<u8> = (0..16384).map(|i| (i * 31 % 251) as u8).collect();
        let mut new = old.clone();
        new[100..120].fill(0xAA);
        new.extend_from_slice(b"FF-PowerMeter-native-v1.3.0");
        let mut patch = Vec::new();
        Bsdiff::new(&old, &new)
            .compare(io::Cursor::new(&mut patch))
            .unwrap();
        let mut rebuilt = Vec::new();
        Bspatch::new(&patch)
            .unwrap()
            .apply(&old, &mut rebuilt)
            .unwrap();
        assert_eq!(rebuilt, new);
        assert!(patch.len() < 1024);
    }
}
