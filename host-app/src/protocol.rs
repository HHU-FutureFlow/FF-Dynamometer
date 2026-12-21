use serde::{Deserialize, Serialize};

pub const SYNC1: u8 = 0xAA;
pub const SYNC2: u8 = 0x55;
pub const MAX_PAYLOAD: usize = 264;
pub const CFG_MAGIC: u32 = 0x4346_4731; // "CFG1"
pub const APP_MAX_SIZE: usize = 61_440; // 60 KB
pub const W25Q_LOG_SECTOR_COUNT: u32 = 238;
pub const W25Q_LOG_RECORDS_PER_SECTOR: u32 = 256;
pub const W25Q_LOG_MAX_RECORDS: u32 = W25Q_LOG_SECTOR_COUNT * W25Q_LOG_RECORDS_PER_SECTOR;

pub mod cmd {
    pub const GET_INFO: u8 = 0x01;
    pub const GET_LIVE: u8 = 0x02;
    pub const STREAM_CTRL: u8 = 0x03;
    pub const LOG_INFO: u8 = 0x10;
    pub const LOG_READ: u8 = 0x11;
    pub const LOG_CLEAR: u8 = 0x12;
    pub const CFG_GET: u8 = 0x20;
    pub const CFG_SET: u8 = 0x21;
    pub const ENERGY_RESET: u8 = 0x22;
    pub const OTA_BEGIN: u8 = 0x30;
    pub const OTA_DATA: u8 = 0x31;
    pub const OTA_COMMIT: u8 = 0x32;
}

pub mod status {
    pub const OK: u8 = 0x00;
    pub const BAD_CRC: u8 = 0x01;
    pub const BAD_PARAM: u8 = 0x02;
    pub const UNKNOWN_CMD: u8 = 0x03;
    pub const BUSY: u8 = 0x04;
    pub const FLASH_ERR: u8 = 0x05;
}

pub mod boot_anim_flags {
    pub const DIS_STARS: u8 = 1 << 0;
    pub const DIS_CURTAIN: u8 = 1 << 1;
    pub const DIS_SHIMMER: u8 = 1 << 2;
    pub const DIS_TF_LOGO: u8 = 1 << 3;
    pub const MASK: u8 = 0x0F;
}

pub mod ui_anim_flags {
    pub const DIS_ALL: u8 = 1 << 0;
    pub const DIS_WIPE: u8 = 1 << 1;
    pub const DIS_PIPS: u8 = 1 << 2;
    pub const DIS_CHROME: u8 = 1 << 3;
    pub const DIS_BARS: u8 = 1 << 4;
    pub const DIS_SLIDE: u8 = 1 << 5;
    pub const DIS_LIST: u8 = 1 << 6;
    pub const DIS_TOAST: u8 = 1 << 7;
}

pub mod anim_speed {
    pub const NORMAL: u8 = 0;
    pub const FAST: u8 = 1;
    pub const SLOW: u8 = 2;
}

pub mod boot_anim_hold {
    pub const NORMAL: u8 = 0;
    pub const SHORT: u8 = 1;
    pub const LONG: u8 = 2;
}

pub fn status_name(code: u8) -> &'static str {
    match code {
        status::OK => "OK",
        status::BAD_CRC => "BAD_CRC",
        status::BAD_PARAM => "BAD_PARAM",
        status::UNKNOWN_CMD => "UNKNOWN_CMD",
        status::BUSY => "BUSY",
        status::FLASH_ERR => "FLASH_ERR",
        _ => "UNKNOWN",
    }
}

const PAGE_NAMES: [&str; 4] = ["MAIN", "STATS", "WAVE", "SET"];

pub fn crc16_ccitt(data: &[u8]) -> u16 {
    let mut crc: u16 = 0xFFFF;
    for &byte in data {
        crc ^= (byte as u16) << 8;
        for _ in 0..8 {
            if (crc & 0x8000) != 0 {
                crc = (crc << 1) ^ 0x1021;
            } else {
                crc <<= 1;
            }
        }
    }
    crc
}

pub fn crc32_ieee(data: &[u8]) -> u32 {
    crc32fast::hash(data)
}

pub fn build_frame(cmd: u8, payload: &[u8]) -> Result<Vec<u8>, String> {
    if payload.len() > MAX_PAYLOAD {
        return Err(format!("负载过长: {} > {}", payload.len(), MAX_PAYLOAD));
    }
    let mut frame = Vec::with_capacity(7 + payload.len());
    frame.push(SYNC1);
    frame.push(SYNC2);
    frame.push(cmd);
    let len_le = (payload.len() as u16).to_le_bytes();
    frame.extend_from_slice(&len_le);
    frame.extend_from_slice(payload);
    let crc = crc16_ccitt(&frame[2..]);
    frame.extend_from_slice(&crc.to_le_bytes());
    Ok(frame)
}

#[derive(Debug, Clone)]
pub struct ParsedFrame {
    pub cmd: u8,
    pub payload: Vec<u8>,
    pub valid_crc: bool,
}

pub struct FrameParser {
    state: u8,
    cmd: u8,
    len: usize,
    pos: usize,
    crc: u16,
    buf: Vec<u8>,
}

impl Default for FrameParser {
    fn default() -> Self {
        Self::new()
    }
}

impl FrameParser {
    pub fn new() -> Self {
        Self {
            state: 0,
            cmd: 0,
            len: 0,
            pos: 0,
            crc: 0,
            buf: vec![0u8; 3 + MAX_PAYLOAD],
        }
    }

    pub fn feed<F: FnMut(ParsedFrame)>(&mut self, chunk: &[u8], mut on_frame: F) {
        for &b in chunk {
            match self.state {
                0 => {
                    if b == SYNC1 {
                        self.state = 1;
                    }
                }
                1 => {
                    if b == SYNC2 {
                        self.state = 2;
                    } else if b != SYNC1 {
                        self.state = 0;
                    }
                }
                2 => {
                    self.cmd = b;
                    self.buf[0] = b;
                    self.state = 3;
                }
                3 => {
                    self.len = b as usize;
                    self.buf[1] = b;
                    self.state = 4;
                }
                4 => {
                    self.len |= (b as usize) << 8;
                    self.buf[2] = b;
                    if self.len > MAX_PAYLOAD {
                        self.state = 0;
                    } else if self.len == 0 {
                        self.pos = 0;
                        self.state = 6;
                    } else {
                        self.pos = 0;
                        self.state = 5;
                    }
                }
                5 => {
                    self.buf[3 + self.pos] = b;
                    self.pos += 1;
                    if self.pos >= self.len {
                        self.state = 6;
                    }
                }
                6 => {
                    self.crc = b as u16;
                    self.state = 7;
                }
                7 => {
                    self.crc |= (b as u16) << 8;
                    let calc = crc16_ccitt(&self.buf[..3 + self.len]);
                    let frame = ParsedFrame {
                        cmd: self.cmd,
                        payload: self.buf[3..3 + self.len].to_vec(),
                        valid_crc: calc == self.crc,
                    };
                    self.state = 0;
                    on_frame(frame);
                }
                _ => self.state = 0,
            }
        }
    }
}

fn read_u16_le(b: &[u8], off: usize) -> u16 {
    u16::from_le_bytes([b[off], b[off + 1]])
}

fn read_i16_le(b: &[u8], off: usize) -> i16 {
    i16::from_le_bytes([b[off], b[off + 1]])
}

fn read_u32_le(b: &[u8], off: usize) -> u32 {
    u32::from_le_bytes([b[off], b[off + 1], b[off + 2], b[off + 3]])
}

fn read_i32_le(b: &[u8], off: usize) -> i32 {
    i32::from_le_bytes([b[off], b[off + 1], b[off + 2], b[off + 3]])
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct DeviceInfo {
    pub status: u8,
    pub fw_version_raw: u32,
    pub fw_version: String,
    pub bl_version_raw: u16,
    pub bl_version: String,
    pub uid_hex: String,
    pub jedec_id: u32,
    pub jedec_hex: String,
    pub flash_ok: bool,
    pub flags_lo: u8,
    pub log_count: u32,
    pub log_newest: u32,
}

pub fn decode_info(payload: &[u8]) -> Result<DeviceInfo, String> {
    if payload.len() < 32 {
        return Err(format!("GET_INFO 长度异常: {}", payload.len()));
    }
    let fw_ver = read_u32_le(payload, 1);
    let bl_ver = read_u16_le(payload, 5);
    let uid_hex: String = payload[7..19].iter().map(|b| format!("{b:02X}")).collect();
    let jedec_id =
        (payload[19] as u32) | ((payload[20] as u32) << 8) | ((payload[21] as u32) << 16);
    Ok(DeviceInfo {
        status: payload[0],
        fw_version_raw: fw_ver,
        fw_version: format!(
            "v{}.{}.{}",
            (fw_ver >> 16) & 0xFF,
            (fw_ver >> 8) & 0xFF,
            fw_ver & 0xFF
        ),
        bl_version_raw: bl_ver,
        bl_version: format!("v{}.{}", (bl_ver >> 8) & 0xFF, bl_ver & 0xFF),
        uid_hex,
        jedec_id,
        jedec_hex: format!("0x{jedec_id:06X}"),
        flash_ok: jedec_id != 0 && jedec_id != 0xFF_FFFF,
        flags_lo: payload[22],
        log_count: read_u32_le(payload, 23),
        log_newest: read_u32_le(payload, 27),
    })
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct LiveSample {
    pub status: u8,
    pub uptime_100ms: u32,
    pub uptime_s: f64,
    pub voltage_mv: u16,
    pub voltage_v: f64,
    pub temp_01c: i16,
    pub temp_c: f64,
    pub current_ma: i32,
    pub current_a: f64,
    pub power_mw: i32,
    pub power_w: f64,
    pub mah: u32,
    pub mwh: u32,
    pub ah: f64,
    pub wh: f64,
    pub log_seq: u32,
    pub flags: u16,
    pub keys_raw: u8,
    pub key1_down: bool,
    pub key2_down: bool,
    pub ui_page: u8,
    pub ui_page_name: String,
}

pub fn decode_live(payload: &[u8]) -> Result<LiveSample, String> {
    if payload.len() < 33 {
        return Err(format!("GET_LIVE 长度异常: {}", payload.len()));
    }
    let uptime_100ms = read_u32_le(payload, 1);
    let voltage_mv = read_u16_le(payload, 5);
    let temp_01c = read_i16_le(payload, 7);
    let current_ma = read_i32_le(payload, 9);
    let power_mw = read_i32_le(payload, 13);
    let mah = read_u32_le(payload, 17);
    let mwh = read_u32_le(payload, 21);
    let log_seq = read_u32_le(payload, 25);
    let flags = read_u16_le(payload, 29);
    let keys_raw = payload[31];
    let ui_page = payload[32];
    let page_name = PAGE_NAMES.get(ui_page as usize).copied().unwrap_or("MAIN");

    Ok(LiveSample {
        status: payload[0],
        uptime_100ms,
        uptime_s: uptime_100ms as f64 / 10.0,
        voltage_mv,
        voltage_v: voltage_mv as f64 / 1000.0,
        temp_01c,
        temp_c: temp_01c as f64 / 10.0,
        current_ma,
        current_a: current_ma as f64 / 1000.0,
        power_mw,
        power_w: power_mw as f64 / 1000.0,
        mah,
        mwh,
        ah: mah as f64 / 1000.0,
        wh: mwh as f64 / 1000.0,
        log_seq,
        flags,
        keys_raw,
        key1_down: (keys_raw & 0x01) != 0,
        key2_down: (keys_raw & 0x02) != 0,
        ui_page,
        ui_page_name: page_name.to_string(),
    })
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct LogInfo {
    pub status: u8,
    pub oldest_seq: u32,
    pub newest_seq: u32,
    pub count: u32,
    pub capacity: u32,
}

pub fn decode_log_info(payload: &[u8]) -> Result<LogInfo, String> {
    if payload.len() < 13 {
        return Err(format!("LOG_INFO 长度异常: {}", payload.len()));
    }
    Ok(LogInfo {
        status: payload[0],
        oldest_seq: read_u32_le(payload, 1),
        newest_seq: read_u32_le(payload, 5),
        count: read_u32_le(payload, 9),
        capacity: W25Q_LOG_MAX_RECORDS,
    })
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct LogRecord {
    pub seq: u32,
    pub uptime_100ms: u32,
    pub uptime_s: f64,
    pub voltage_mv: u16,
    pub voltage_v: f64,
    pub current_ma: i32,
    pub current_a: f64,
    pub power_mw: i64,
    pub power_w: f64,
    pub temp_01c: i16,
    pub temp_c: f64,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct LogReadSlice {
    pub status: u8,
    pub count: u8,
    pub records: Vec<LogRecord>,
}

pub fn decode_log_read(payload: &[u8]) -> Result<LogReadSlice, String> {
    if payload.len() < 5 {
        return Err(format!("LOG_READ 长度异常: {}", payload.len()));
    }
    let count = payload[1];
    let mut records = Vec::with_capacity(count as usize);
    let mut off = 5;
    for _ in 0..count {
        if off + 16 > payload.len() {
            break;
        }
        let seq = read_u32_le(payload, off);
        let uptime_100ms = read_u32_le(payload, off + 4);
        let current_ma = read_i32_le(payload, off + 8);
        let voltage_mv = read_u16_le(payload, off + 12);
        let temp_01c = read_i16_le(payload, off + 14);
        let power_mw = (voltage_mv as i64 * current_ma as i64) / 1000;
        records.push(LogRecord {
            seq,
            uptime_100ms,
            uptime_s: uptime_100ms as f64 / 10.0,
            voltage_mv,
            voltage_v: voltage_mv as f64 / 1000.0,
            current_ma,
            current_a: current_ma as f64 / 1000.0,
            power_mw,
            power_w: power_mw as f64 / 1000.0,
            temp_01c,
            temp_c: temp_01c as f64 / 10.0,
        });
        off += 16;
    }
    Ok(LogReadSlice {
        status: payload[0],
        count,
        records,
    })
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct DeviceConfig {
    #[serde(default = "default_magic")]
    pub magic: u32,
    #[serde(default)]
    pub seq: u32,
    #[serde(default = "default_shunt")]
    pub shunt_uohm: u32,
    #[serde(default = "default_gain")]
    pub v_gain_ppm: u32,
    #[serde(default)]
    pub v_offset_mv: i32,
    #[serde(default = "default_gain")]
    pub i_gain_ppm: u32,
    #[serde(default)]
    pub i_offset_ma: i32,
    #[serde(default = "default_ovp")]
    pub ovp_mv: u32,
    #[serde(default = "default_ocp")]
    pub ocp_ma: u32,
    #[serde(default = "default_otp")]
    pub otp_01c: i16,
    #[serde(default = "default_vp_min")]
    pub vp_min_mv: u16,
    #[serde(default = "default_vp_max")]
    pub vp_max_mv: u16,
    #[serde(default = "default_backlight")]
    pub backlight_pct: u8,
    #[serde(default)]
    pub lcd_rotation: u8,
    #[serde(default = "default_one")]
    pub lcd_invert: u8,
    #[serde(default)]
    pub lcd_bgr: u8,
    #[serde(default)]
    pub boot_anim_disable: u8,
    #[serde(default)]
    pub boot_anim_flags: u8,
    #[serde(default)]
    pub ui_anim_flags: u8,
    #[serde(default)]
    pub anim_speed: u8,
    #[serde(default)]
    pub boot_anim_hold: u8,
    #[serde(default)]
    pub crc32: u32,
}

fn default_magic() -> u32 {
    CFG_MAGIC
}
fn default_shunt() -> u32 {
    500
}
fn default_gain() -> u32 {
    1_000_000
}
fn default_ovp() -> u32 {
    34_000
}
fn default_ocp() -> u32 {
    30_000
}
fn default_otp() -> i16 {
    600
}
fn default_vp_min() -> u16 {
    10_000
}
fn default_vp_max() -> u16 {
    29_200
}
fn default_backlight() -> u8 {
    100
}
fn default_one() -> u8 {
    1
}

pub fn decode_config(payload: &[u8]) -> Result<DeviceConfig, String> {
    if payload.len() < 65 {
        return Err(format!("CFG_GET 长度异常: {}", payload.len()));
    }
    let b = &payload[1..65];
    Ok(DeviceConfig {
        magic: read_u32_le(b, 0),
        seq: read_u32_le(b, 4),
        shunt_uohm: read_u32_le(b, 8),
        v_gain_ppm: read_u32_le(b, 12),
        v_offset_mv: read_i32_le(b, 16),
        i_gain_ppm: read_u32_le(b, 20),
        i_offset_ma: read_i32_le(b, 24),
        ovp_mv: read_u32_le(b, 28),
        ocp_ma: read_u32_le(b, 32),
        otp_01c: read_i16_le(b, 36),
        vp_min_mv: read_u16_le(b, 38),
        vp_max_mv: read_u16_le(b, 40),
        backlight_pct: b[42],
        lcd_rotation: b[43],
        lcd_invert: b[44],
        lcd_bgr: b[45],
        boot_anim_disable: b[46],
        boot_anim_flags: b[47] & boot_anim_flags::MASK,
        ui_anim_flags: b[48],
        anim_speed: if b[49] <= anim_speed::SLOW { b[49] } else { anim_speed::NORMAL },
        boot_anim_hold: if b[50] <= boot_anim_hold::LONG { b[50] } else { boot_anim_hold::NORMAL },
        crc32: read_u32_le(b, 60),
    })
}

pub fn encode_config(cfg: &DeviceConfig) -> [u8; 64] {
    let mut b = [0u8; 64];
    b[0..4].copy_from_slice(&CFG_MAGIC.to_le_bytes());
    b[4..8].copy_from_slice(&cfg.seq.to_le_bytes());
    b[8..12].copy_from_slice(&cfg.shunt_uohm.max(1).to_le_bytes());
    b[12..16].copy_from_slice(&cfg.v_gain_ppm.max(1).to_le_bytes());
    b[16..20].copy_from_slice(&cfg.v_offset_mv.to_le_bytes());
    b[20..24].copy_from_slice(&cfg.i_gain_ppm.max(1).to_le_bytes());
    b[24..28].copy_from_slice(&cfg.i_offset_ma.to_le_bytes());
    b[28..32].copy_from_slice(&cfg.ovp_mv.to_le_bytes());
    b[32..36].copy_from_slice(&cfg.ocp_ma.to_le_bytes());
    b[36..38].copy_from_slice(&cfg.otp_01c.to_le_bytes());
    b[38..40].copy_from_slice(&cfg.vp_min_mv.to_le_bytes());
    b[40..42].copy_from_slice(&cfg.vp_max_mv.to_le_bytes());
    b[42] = cfg.backlight_pct.min(100);
    b[43] = u8::from(cfg.lcd_rotation != 0);
    b[44] = u8::from(cfg.lcd_invert != 0);
    b[45] = u8::from(cfg.lcd_bgr != 0);
    b[46] = u8::from(cfg.boot_anim_disable != 0);
    b[47] = cfg.boot_anim_flags & boot_anim_flags::MASK;
    b[48] = cfg.ui_anim_flags;
    b[49] = if cfg.anim_speed <= anim_speed::SLOW { cfg.anim_speed } else { anim_speed::NORMAL };
    b[50] = if cfg.boot_anim_hold <= boot_anim_hold::LONG { cfg.boot_anim_hold } else { boot_anim_hold::NORMAL };
    let crc = crc32_ieee(&b[0..60]);
    b[60..64].copy_from_slice(&crc.to_le_bytes());
    b
}

pub fn encode_log_read_payload(start_seq: u32, count: u8) -> [u8; 6] {
    let mut pl = [0u8; 6];
    pl[0..4].copy_from_slice(&start_seq.to_le_bytes());
    pl[4] = count.clamp(1, 15);
    pl[5] = 0;
    pl
}

pub fn encode_ota_begin_payload(size: u32, crc32: u32, version_raw: u32) -> [u8; 12] {
    let mut pl = [0u8; 12];
    pl[0..4].copy_from_slice(&size.to_le_bytes());
    pl[4..8].copy_from_slice(&crc32.to_le_bytes());
    pl[8..12].copy_from_slice(&version_raw.to_le_bytes());
    pl
}

pub fn encode_ota_data_payload(offset: u32, chunk: &[u8]) -> Vec<u8> {
    let mut pl = Vec::with_capacity(4 + chunk.len());
    pl.extend_from_slice(&offset.to_le_bytes());
    pl.extend_from_slice(chunk);
    pl
}

pub fn parse_version_u32(ver_str: &str) -> u32 {
    let s = ver_str.trim().trim_start_matches(['v', 'V']);
    let mut parts = s.split('.').map(|p| p.parse::<u32>().ok());
    match (parts.next(), parts.next(), parts.next()) {
        (Some(Some(maj)), Some(Some(min)), Some(Some(pat))) => {
            ((maj.min(255)) << 16) | ((min.min(255)) << 8) | (pat.min(255))
        }
        _ => 0x0001_0200,
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn crc_vectors() {
        assert_eq!(crc32_ieee(b"123456789"), 0xCBF4_3926);
        assert_eq!(crc16_ccitt(b"123456789"), 0x29B1);
    }

    #[test]
    fn config_roundtrip() {
        let cfg = DeviceConfig {
            magic: CFG_MAGIC,
            seq: 3,
            shunt_uohm: 500,
            v_gain_ppm: 1_000_000,
            v_offset_mv: -12,
            i_gain_ppm: 1_001_000,
            i_offset_ma: 5,
            ovp_mv: 28_500,
            ocp_ma: 30_000,
            otp_01c: 550,
            vp_min_mv: 10_000,
            vp_max_mv: 29_200,
            backlight_pct: 70,
            lcd_rotation: 1,
            lcd_invert: 1,
            lcd_bgr: 0,
            boot_anim_disable: 1,
            boot_anim_flags: boot_anim_flags::DIS_STARS | boot_anim_flags::DIS_SHIMMER,
            ui_anim_flags: ui_anim_flags::DIS_WIPE | ui_anim_flags::DIS_TOAST,
            anim_speed: anim_speed::FAST,
            boot_anim_hold: boot_anim_hold::SHORT,
            crc32: 0,
        };
        let enc = encode_config(&cfg);
        assert_eq!(enc[46], 1);
        assert_eq!(enc[47], boot_anim_flags::DIS_STARS | boot_anim_flags::DIS_SHIMMER);
        assert_eq!(enc[48], ui_anim_flags::DIS_WIPE | ui_anim_flags::DIS_TOAST);
        assert_eq!(enc[49], anim_speed::FAST);
        assert_eq!(enc[50], boot_anim_hold::SHORT);
        let mut with_status = vec![0u8];
        with_status.extend_from_slice(&enc);
        let dec = decode_config(&with_status).unwrap();
        assert_eq!(dec.backlight_pct, 70);
        assert_eq!(dec.lcd_rotation, 1);
        assert_eq!(dec.boot_anim_disable, 1);
        assert_eq!(dec.boot_anim_flags, boot_anim_flags::DIS_STARS | boot_anim_flags::DIS_SHIMMER);
        assert_eq!(dec.ui_anim_flags, ui_anim_flags::DIS_WIPE | ui_anim_flags::DIS_TOAST);
        assert_eq!(dec.anim_speed, anim_speed::FAST);
        assert_eq!(dec.boot_anim_hold, boot_anim_hold::SHORT);
        assert_eq!(dec.ovp_mv, 28_500);
        assert_eq!(dec.otp_01c, 550);
        assert_eq!(dec.v_offset_mv, -12);
        assert_eq!(dec.crc32, crc32_ieee(&enc[..60]));
    }

    #[test]
    fn frame_parser_noise_and_split() {
        let f1 = build_frame(cmd::GET_INFO, &[]).unwrap();
        let f2 = build_frame(cmd::STREAM_CTRL, &[1]).unwrap();
        let mut stream = vec![0x00, 0x13, 0xAA];
        stream.extend_from_slice(&f1);
        stream.extend_from_slice(&f2);

        let mut parser = FrameParser::new();
        let mut got = Vec::new();
        parser.feed(&stream[..6], |f| got.push(f));
        assert!(got.is_empty());
        parser.feed(&stream[6..], |f| got.push(f));
        assert_eq!(got.len(), 2);
        assert!(got[0].valid_crc && got[0].cmd == cmd::GET_INFO);
        assert!(got[1].valid_crc && got[1].cmd == cmd::STREAM_CTRL && got[1].payload == [1]);
    }

    #[test]
    fn decode_payloads() {
        let mut info = [0u8; 32];
        info[1..5].copy_from_slice(&0x0001_0200u32.to_le_bytes());
        info[5..7].copy_from_slice(&0x0100u16.to_le_bytes());
        info[19] = 0x14;
        info[20] = 0x40;
        info[21] = 0xEF;
        info[23..27].copy_from_slice(&600u32.to_le_bytes());
        let d = decode_info(&info).unwrap();
        assert_eq!(d.fw_version, "v1.2.0");
        assert_eq!(d.bl_version, "v1.0");
        assert!(d.flash_ok);
        assert_eq!(d.jedec_id, 0xEF4014);

        let mut live = [0u8; 33];
        live[1..5].copy_from_slice(&125u32.to_le_bytes());
        live[5..7].copy_from_slice(&24_150u16.to_le_bytes());
        live[7..9].copy_from_slice(&352i16.to_le_bytes());
        live[9..13].copy_from_slice(&5_200i32.to_le_bytes());
        live[13..17].copy_from_slice(&125_580i32.to_le_bytes());
        live[32] = 2;
        let l = decode_live(&live).unwrap();
        assert!((l.voltage_v - 24.15).abs() < 1e-6);
        assert!((l.current_a - 5.2).abs() < 1e-6);
        assert_eq!(l.ui_page_name, "WAVE");
    }

    #[test]
    fn version_parse() {
        assert_eq!(parse_version_u32("v1.2.3"), 0x0001_0203);
        assert_eq!(parse_version_u32("2.0.10"), 0x0002_000A);
    }
}
