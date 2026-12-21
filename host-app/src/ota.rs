use crate::http;
use crate::protocol::{self, DeviceInfo};
use crate::serial::SerialManager;
use crate::updater::{
    compare_semver, get_download_base_url, normalize_semver, resolve_asset_url,
};
use serde::{Deserialize, Serialize};
use sha2::{Digest, Sha256};
use std::fs;
use std::path::{Path, PathBuf};
use std::time::Instant;

#[derive(Debug, Clone)]
pub struct FirmwareFileMeta {
    pub file_path: String,
    pub size: usize,
    pub valid_size: bool,
    pub crc32_hex: String,
    pub chunks: usize,
    pub version: Option<String>,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct FirmwareOtaAsset {
    pub file: String,
    pub size: usize,
    pub crc32: String,
    pub sha256: String,
    pub url: String,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct FirmwareManifest {
    pub schema_version: u32,
    pub version: String,
    #[serde(default)]
    pub release_date: String,
    pub min_host_version: String,
    pub min_bootloader_version: String,
    pub notes_url: String,
    #[serde(default)]
    pub changelog: String,
    pub ota: FirmwareOtaAsset,
}

#[derive(Debug, Clone)]
pub struct FirmwareCheckResult {
    pub manifest: FirmwareManifest,
    pub update_available: bool,
    pub can_ota: bool,
    pub reason: String,
}

pub fn inspect_firmware_file(file_path: &Path) -> Result<FirmwareFileMeta, String> {
    let data = fs::read(file_path).map_err(|e| format!("读取固件失败: {e}"))?;
    let crc = protocol::crc32_ieee(&data);
    let valid_size = !data.is_empty() && data.len() <= protocol::APP_MAX_SIZE;
    Ok(FirmwareFileMeta {
        file_path: file_path.to_string_lossy().into_owned(),
        size: data.len(),
        valid_size,
        crc32_hex: format!("0x{crc:08X}"),
        chunks: data.len().div_ceil(256),
        version: None,
    })
}

pub fn run_ota_update<F>(
    serial: &SerialManager,
    file_path: &Path,
    version_str: &str,
    mut on_progress: F,
) -> Result<(usize, String), String>
where
    F: FnMut(u8, u8, u64, String),
{
    let data = fs::read(file_path).map_err(|e| format!("读取固件失败: {e}"))?;
    if data.is_empty() || data.len() > protocol::APP_MAX_SIZE {
        return Err(format!(
            "文件大小无效 ({} B)，上限 {} B",
            data.len(),
            protocol::APP_MAX_SIZE
        ));
    }
    let image_crc = protocol::crc32_ieee(&data);
    let version_raw = protocol::parse_version_u32(version_str);
    let started = Instant::now();

    let _ = serial.send_command(protocol::cmd::STREAM_CTRL, &[0], 1000);
    on_progress(0, 0, 0, format!("准备升级 ({} B)...", data.len()));

    let begin_pl = protocol::encode_ota_begin_payload(data.len() as u32, image_crc, version_raw);
    let begin_rsp = serial.send_command(protocol::cmd::OTA_BEGIN, &begin_pl, 10_000)?;
    if begin_rsp.first().copied() != Some(protocol::status::OK) {
        return Err(format!(
            "OTA_BEGIN 失败: {}",
            protocol::status_name(begin_rsp.first().copied().unwrap_or(0xFF))
        ));
    }

    let mut offset = 0usize;
    while offset < data.len() {
        let end = (offset + 256).min(data.len());
        let pl = protocol::encode_ota_data_payload(offset as u32, &data[offset..end]);
        let rsp = serial.send_command(protocol::cmd::OTA_DATA, &pl, 4000)?;
        if rsp.first().copied() != Some(protocol::status::OK) || rsp.len() < 5 {
            return Err(format!(
                "OTA_DATA 失败 @0x{offset:X}: {}",
                protocol::status_name(rsp.first().copied().unwrap_or(0xFF))
            ));
        }
        let ack_off = u32::from_le_bytes([rsp[1], rsp[2], rsp[3], rsp[4]]) as usize;
        if ack_off != end {
            return Err(format!("偏移校验不匹配: 期望 {end}, 实际 {ack_off}"));
        }
        offset = ack_off;
        let elapsed = started.elapsed().as_secs_f64().max(0.05);
        let pct = ((offset as f64 / data.len() as f64) * 100.0).round() as u8;
        on_progress(
            1,
            pct,
            (offset as f64 / elapsed) as u64,
            format!("写入 {offset} / {} B", data.len()),
        );
    }

    on_progress(2, 100, 0, "正在提交...".into());
    let commit_rsp = serial.send_command(protocol::cmd::OTA_COMMIT, &[], 10_000)?;
    if commit_rsp.first().copied() != Some(protocol::status::OK) {
        return Err(format!(
            "OTA_COMMIT 失败: {}",
            protocol::status_name(commit_rsp.first().copied().unwrap_or(0xFF))
        ));
    }
    on_progress(3, 100, 0, "升级已提交，设备即将重启".into());
    Ok((data.len(), format!("0x{image_crc:08X}")))
}

pub fn check_firmware_update(
    device_info: Option<&DeviceInfo>,
    host_version: &str,
    update_base_url: &str,
) -> Result<FirmwareCheckResult, String> {
    let base = get_download_base_url(update_base_url)?;
    let url = format!("{base}/firmware-manifest.json");
    let text = http::get_text(&url, 10_000)?;
    if http::looks_like_html(&text) {
        return Err("服务器返回了网页而非固件清单，请检查更新源或网络设置".into());
    }
    let mut raw: FirmwareManifest =
        serde_json::from_str(&text).map_err(|e| format!("固件清单解析失败: {e}"))?;
    raw.changelog = crate::richtext::strip_dangerous_html(&raw.changelog);
    if raw.schema_version != 1 {
        return Err(format!("不支持的清单版本: {}", raw.schema_version));
    }
    if raw.ota.size == 0 || raw.ota.size > protocol::APP_MAX_SIZE {
        return Err("固件大小超出限制".into());
    }
    http::validate_safe_url(&raw.ota.url, false)?;
    http::validate_safe_url(&raw.notes_url, false)?;

    let latest = normalize_semver(&raw.version).ok_or_else(|| "固件版本号无效".to_string())?;
    let min_host = normalize_semver(&raw.min_host_version).ok_or_else(|| "minHostVersion 无效".to_string())?;
    let min_bl = normalize_semver(&raw.min_bootloader_version).ok_or_else(|| "minBootloaderVersion 无效".to_string())?;
    let host_ok = compare_semver(host_version, &min_host)? >= 0;

    let (update_available, can_ota, reason) = if let Some(dev) = device_info {
        let cur = normalize_semver(&dev.fw_version).unwrap_or_default();
        let bl_ok = normalize_semver(&dev.bl_version)
            .map(|b| compare_semver(&b, &min_bl).unwrap_or(-1) >= 0)
            .unwrap_or(true);
        let cmp = compare_semver(&latest, &cur)?;
        if cmp == 0 {
            (false, false, "设备固件已是最新版本".into())
        } else if cmp < 0 {
            (false, false, format!("当前 v{cur} 高于发布版 v{latest}"))
        } else if bl_ok && host_ok {
            (true, true, format!("发现新固件 v{latest}"))
        } else {
            let mut msg = Vec::new();
            if !bl_ok {
                msg.push(format!("引导程序需 >= v{min_bl}"));
            }
            if !host_ok {
                msg.push(format!("上位机需 >= v{min_host}"));
            }
            (true, false, msg.join("；"))
        }
    } else {
        (false, false, "连接设备后可自动对比版本".into())
    };

    Ok(FirmwareCheckResult {
        manifest: raw,
        update_available,
        can_ota,
        reason,
    })
}

pub fn download_and_verify_firmware<F>(
    manifest: &FirmwareManifest,
    cache_dir: PathBuf,
    update_base_url: &str,
    mut on_progress: F,
) -> Result<FirmwareFileMeta, String>
where
    F: FnMut(u8),
{
    let url = resolve_asset_url(&manifest.ota.file, &manifest.ota.url, update_base_url)?;
    let buf = http::get_bytes(&url, protocol::APP_MAX_SIZE, 15_000, |got, total| {
        let pct = ((got as f64 / total.max(1) as f64) * 100.0).round() as u8;
        on_progress(pct);
    })?;
    if buf.len() != manifest.ota.size {
        return Err(format!(
            "大小不匹配: 期望 {} B, 实际 {} B",
            manifest.ota.size,
            buf.len()
        ));
    }
    let sha_hex = format!("{:x}", Sha256::digest(&buf));
    if sha_hex != manifest.ota.sha256.to_lowercase() {
        return Err("SHA256 校验失败".into());
    }
    let crc = protocol::crc32_ieee(&buf);
    let crc_hex = format!("0x{crc:08X}");
    let expected_crc = format!(
        "0x{}",
        manifest
            .ota
            .crc32
            .trim_start_matches("0x")
            .trim_start_matches("0X")
            .to_uppercase()
    );
    if crc_hex != expected_crc {
        return Err("CRC32 校验失败".into());
    }
    fs::create_dir_all(&cache_dir).map_err(|e| format!("创建缓存目录失败: {e}"))?;
    let target = cache_dir.join(format!("FF-PowerMeter-ota-{}.bin", manifest.version));
    let tmp = cache_dir.join(format!("FF-PowerMeter-ota-{}.bin.tmp", manifest.version));
    fs::write(&tmp, &buf).map_err(|e| format!("写入缓存失败: {e}"))?;
    fs::rename(&tmp, &target).map_err(|e| format!("保存缓存失败: {e}"))?;
    Ok(FirmwareFileMeta {
        file_path: target.to_string_lossy().into_owned(),
        size: buf.len(),
        valid_size: true,
        crc32_hex: crc_hex,
        chunks: buf.len().div_ceil(256),
        version: Some(format!("v{}", manifest.version)),
    })
}
