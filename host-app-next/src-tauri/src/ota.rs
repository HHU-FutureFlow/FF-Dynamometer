use crate::protocol::{self, DeviceInfo};
use crate::serial::SerialManager;
use crate::updater::{
    compare_semver, get_download_base_url, normalize_semver, resolve_asset_url, validate_safe_url,
};
use futures_util::StreamExt;
use serde::{Deserialize, Serialize};
use sha2::{Digest, Sha256};
use std::fs;
use std::path::{Path, PathBuf};
use std::time::{Duration, Instant};
use tauri::{AppHandle, Emitter};

#[derive(Debug, Clone, Serialize)]
#[serde(rename_all = "camelCase")]
pub struct FirmwareFileMeta {
    pub file_path: String,
    pub size: usize,
    pub max_size: usize,
    pub valid_size: bool,
    pub crc32: u32,
    pub crc32_hex: String,
    pub sha256: Option<String>,
    pub chunks: usize,
    pub version: Option<String>,
}

#[derive(Debug, Clone, Serialize)]
#[serde(rename_all = "camelCase")]
pub struct OtaProgressEvent {
    pub stage: &'static str,
    pub sent: usize,
    pub total: usize,
    pub pct: u8,
    pub speed_bps: u64,
    pub message: String,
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

#[derive(Debug, Clone, Serialize)]
#[serde(rename_all = "camelCase")]
pub struct FirmwareEvaluation {
    pub state: &'static str,
    pub update_available: bool,
    pub bootloader_compatible: bool,
    pub host_compatible: bool,
    pub can_ota: bool,
    pub current_version: Option<String>,
    pub latest_version: String,
    pub reason: String,
}

#[derive(Debug, Clone, Serialize)]
#[serde(rename_all = "camelCase")]
pub struct FirmwareCheckResult {
    pub manifest_url: String,
    pub manifest: FirmwareManifest,
    pub evaluation: FirmwareEvaluation,
}

#[derive(Debug, Clone, Serialize)]
#[serde(rename_all = "camelCase")]
pub struct DownloadProgressEvent {
    pub received: usize,
    pub total: usize,
    pub pct: u8,
}

pub fn inspect_firmware_file(file_path: &Path) -> Result<FirmwareFileMeta, String> {
    let data = fs::read(file_path).map_err(|e| format!("读取固件失败: {e}"))?;
    let crc = protocol::crc32_ieee(&data);
    let valid_size = !data.is_empty() && data.len() <= protocol::APP_MAX_SIZE;
    Ok(FirmwareFileMeta {
        file_path: file_path.to_string_lossy().into_owned(),
        size: data.len(),
        max_size: protocol::APP_MAX_SIZE,
        valid_size,
        crc32: crc,
        crc32_hex: format!("0x{crc:08X}"),
        sha256: None,
        chunks: data.len().div_ceil(256),
        version: None,
    })
}

pub async fn run_ota_update(
    app: &AppHandle,
    serial: &SerialManager,
    file_path: &Path,
    version_str: &str,
) -> Result<(usize, String), String> {
    let data = fs::read(file_path).map_err(|e| format!("读取固件失败: {e}"))?;
    if data.is_empty() || data.len() > protocol::APP_MAX_SIZE {
        return Err(format!(
            "文件大小无效 ({} B)，必须在 1 ~ {} B 之间",
            data.len(),
            protocol::APP_MAX_SIZE
        ));
    }

    let image_crc = protocol::crc32_ieee(&data);
    let version_raw = protocol::parse_version_u32(version_str);
    let started = Instant::now();

    let emit_prog = |stage: &'static str, sent: usize, message: String| {
        let elapsed = started.elapsed().as_secs_f64().max(0.05);
        let pct = ((sent as f64 / data.len().max(1) as f64) * 100.0)
            .round()
            .clamp(0.0, 100.0) as u8;
        let _ = app.emit(
            "ota:progress",
            OtaProgressEvent {
                stage,
                sent,
                total: data.len(),
                pct,
                speed_bps: (sent as f64 / elapsed) as u64,
                message,
            },
        );
    };

    let _ = serial
        .send_command(protocol::cmd::STREAM_CTRL, &[0], 1000)
        .await;

    emit_prog("begin", 0, format!("准备升级 ({} B)...", data.len()));
    let begin_pl = protocol::encode_ota_begin_payload(data.len() as u32, image_crc, version_raw);
    let begin_rsp = serial
        .send_command(protocol::cmd::OTA_BEGIN, &begin_pl, 10_000)
        .await?;
    if begin_rsp.first().copied() != Some(protocol::status::OK) {
        return Err(format!(
            "OTA_BEGIN 失败: {}",
            protocol::status_name(begin_rsp.first().copied().unwrap_or(0xFF))
        ));
    }

    let mut offset = 0usize;
    while offset < data.len() {
        let end = (offset + 256).min(data.len());
        let chunk = &data[offset..end];
        let pl = protocol::encode_ota_data_payload(offset as u32, chunk);
        let rsp = serial
            .send_command(protocol::cmd::OTA_DATA, &pl, 4000)
            .await?;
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
        emit_prog("data", offset, format!("正在写入: {offset} / {} B", data.len()));
    }

    emit_prog("commit", data.len(), "正在提交...".into());
    let commit_rsp = serial
        .send_command(protocol::cmd::OTA_COMMIT, &[], 10_000)
        .await?;
    if commit_rsp.first().copied() != Some(protocol::status::OK) {
        return Err(format!(
            "OTA_COMMIT 失败: {}",
            protocol::status_name(commit_rsp.first().copied().unwrap_or(0xFF))
        ));
    }

    emit_prog("done", data.len(), "升级已提交，设备即将重启".into());
    Ok((data.len(), format!("0x{image_crc:08X}")))
}

pub async fn check_firmware_update(
    device_info: Option<DeviceInfo>,
    host_version: &str,
    update_base_url: &str,
) -> Result<FirmwareCheckResult, String> {
    let base = get_download_base_url(update_base_url)?;
    let manifest_url = format!("{base}/firmware-manifest.json");
    let client = reqwest::Client::builder()
        .timeout(Duration::from_secs(10))
        .build()
        .map_err(|e| format!("网络初始化失败: {e}"))?;
    let raw: FirmwareManifest = client
        .get(&manifest_url)
        .header("Accept", "application/json")
        .header("Cache-Control", "no-cache")
        .send()
        .await
        .map_err(|e| format!("检查固件失败: {e}"))?
        .error_for_status()
        .map_err(|e| format!("检查固件失败: {e}"))?
        .json()
        .await
        .map_err(|e| format!("固件清单解析失败: {e}"))?;

    if raw.schema_version != 1 {
        return Err(format!("不支持的固件清单版本: {}", raw.schema_version));
    }
    if raw.ota.size == 0 || raw.ota.size > protocol::APP_MAX_SIZE {
        return Err("固件大小超出限制".into());
    }
    validate_safe_url(&raw.ota.url, false)?;
    validate_safe_url(&raw.notes_url, false)?;

    let latest = normalize_semver(&raw.version).ok_or_else(|| "固件版本号无效".to_string())?;
    let min_host = normalize_semver(&raw.min_host_version).ok_or_else(|| "minHostVersion 无效".to_string())?;
    let min_bl = normalize_semver(&raw.min_bootloader_version).ok_or_else(|| "minBootloaderVersion 无效".to_string())?;
    let host_ok = compare_semver(host_version, &min_host)? >= 0;

    let evaluation = if let Some(dev) = device_info {
        let cur = normalize_semver(&dev.fw_version).unwrap_or_default();
        let bl_ok = normalize_semver(&dev.bl_version)
            .map(|b| compare_semver(&b, &min_bl).unwrap_or(-1) >= 0)
            .unwrap_or(true);
        let cmp = compare_semver(&latest, &cur)?;
        if cmp == 0 {
            FirmwareEvaluation {
                state: "up-to-date",
                update_available: false,
                bootloader_compatible: bl_ok,
                host_compatible: host_ok,
                can_ota: false,
                current_version: Some(cur),
                latest_version: latest,
                reason: "设备固件已是最新版本".into(),
            }
        } else if cmp < 0 {
            FirmwareEvaluation {
                state: "ahead",
                update_available: false,
                bootloader_compatible: bl_ok,
                host_compatible: host_ok,
                can_ota: false,
                current_version: Some(cur.clone()),
                latest_version: latest.clone(),
                reason: format!("设备固件 (v{cur}) 高于发布版 (v{latest})"),
            }
        } else {
            let compatible = bl_ok && host_ok;
            let mut reasons = Vec::new();
            if !bl_ok {
                reasons.push(format!("引导程序版本过低，要求 >= v{min_bl}"));
            }
            if !host_ok {
                reasons.push(format!("上位机版本过低，要求 >= v{min_host}"));
            }
            FirmwareEvaluation {
                state: if compatible { "update-available" } else { "incompatible" },
                update_available: true,
                bootloader_compatible: bl_ok,
                host_compatible: host_ok,
                can_ota: compatible,
                current_version: Some(cur),
                latest_version: latest.clone(),
                reason: if compatible {
                    format!("发现新固件 v{latest}")
                } else {
                    reasons.join("；")
                },
            }
        }
    } else {
        FirmwareEvaluation {
            state: "unknown-device",
            update_available: false,
            bootloader_compatible: true,
            host_compatible: host_ok,
            can_ota: false,
            current_version: None,
            latest_version: latest,
            reason: "连接设备后可自动对比当前固件版本".into(),
        }
    };

    Ok(FirmwareCheckResult {
        manifest_url,
        manifest: raw,
        evaluation,
    })
}

pub async fn download_and_verify_firmware(
    app: &AppHandle,
    manifest: FirmwareManifest,
    cache_dir: PathBuf,
    update_base_url: &str,
) -> Result<FirmwareFileMeta, String> {
    let url = resolve_asset_url(&manifest.ota.file, &manifest.ota.url, update_base_url)?;
    let client = reqwest::Client::builder()
        .timeout(Duration::from_secs(15))
        .build()
        .map_err(|e| format!("网络初始化失败: {e}"))?;
    let resp = client
        .get(&url)
        .send()
        .await
        .map_err(|e| format!("下载固件失败: {e}"))?
        .error_for_status()
        .map_err(|e| format!("下载固件失败: {e}"))?;

    let total = resp.content_length().unwrap_or(manifest.ota.size as u64) as usize;
    if total > protocol::APP_MAX_SIZE {
        return Err("远端文件超出 60 KB 上限".into());
    }

    let mut stream = resp.bytes_stream();
    let mut buf = Vec::with_capacity(manifest.ota.size);
    while let Some(item) = stream.next().await {
        let part = item.map_err(|e| format!("下载中断: {e}"))?;
        if buf.len() + part.len() > protocol::APP_MAX_SIZE {
            return Err("下载数据超出 60 KB 上限".into());
        }
        buf.extend_from_slice(&part);
        let pct = ((buf.len() as f64 / total.max(1) as f64) * 100.0)
            .round()
            .clamp(0.0, 100.0) as u8;
        let _ = app.emit(
            "fw:progress",
            DownloadProgressEvent {
                received: buf.len(),
                total,
                pct,
            },
        );
    }

    if buf.len() != manifest.ota.size {
        return Err(format!(
            "固件大小不匹配: 期望 {} B, 实际 {} B",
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
        manifest.ota.crc32.trim_start_matches("0x").trim_start_matches("0X").to_uppercase()
    );
    if crc_hex != expected_crc {
        return Err("CRC32 校验失败".into());
    }

    fs::create_dir_all(&cache_dir).map_err(|e| format!("创建缓存目录失败: {e}"))?;
    let target = cache_dir.join(format!("FF-PowerMeter-ota-{}.bin", manifest.version));
    let tmp = cache_dir.join(format!("FF-PowerMeter-ota-{}.bin.tmp", manifest.version));
    fs::write(&tmp, &buf).map_err(|e| format!("写入固件缓存失败: {e}"))?;
    fs::rename(&tmp, &target).map_err(|e| format!("保存固件缓存失败: {e}"))?;

    Ok(FirmwareFileMeta {
        file_path: target.to_string_lossy().into_owned(),
        size: buf.len(),
        max_size: protocol::APP_MAX_SIZE,
        valid_size: true,
        crc32: crc,
        crc32_hex: crc_hex,
        sha256: Some(sha_hex),
        chunks: buf.len().div_ceil(256),
        version: Some(format!("v{}", manifest.version)),
    })
}
