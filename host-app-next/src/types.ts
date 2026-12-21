export interface PortEntry {
  path: string;
  manufacturer: string;
  friendlyName: string;
  vendorId: string;
  productId: string;
  isLikelyDevice: boolean;
}

export interface ConnectionStatus {
  connected: boolean;
  portPath: string | null;
}

export interface DeviceInfo {
  status: number;
  fwVersionRaw: number;
  fwVersion: string;
  blVersionRaw: number;
  blVersion: string;
  uidHex: string;
  jedecId: number;
  jedecHex: string;
  flashOk: boolean;
  flagsLo: number;
  logCount: number;
  logNewest: number;
}

export interface LiveSample {
  status: number;
  uptime100ms: number;
  uptimeS: number;
  voltageMv: number;
  voltageV: number;
  temp01c: number;
  tempC: number;
  currentMa: number;
  currentA: number;
  powerMw: number;
  powerW: number;
  mah: number;
  mwh: number;
  ah: number;
  wh: number;
  logSeq: number;
  flags: number;
  keysRaw: number;
  key1Down: boolean;
  key2Down: boolean;
  uiPage: number;
  uiPageName: string;
}

export interface LogInfo {
  status: number;
  oldestSeq: number;
  newestSeq: number;
  count: number;
  capacity: number;
}

export interface LogRecord {
  seq: number;
  uptime100ms: number;
  uptimeS: number;
  voltageMv: number;
  voltageV: number;
  currentMa: number;
  currentA: number;
  powerMw: number;
  powerW: number;
  temp01c: number;
  tempC: number;
}

export interface DeviceConfig {
  magic: number;
  seq: number;
  shunt_uohm: number;
  v_gain_ppm: number;
  v_offset_mv: number;
  i_gain_ppm: number;
  i_offset_ma: number;
  ovp_mv: number;
  ocp_ma: number;
  otp_01c: number;
  vp_min_mv: number;
  vp_max_mv: number;
  backlight_pct: number;
  lcd_rotation: number;
  lcd_invert: number;
  lcd_bgr: number;
  boot_anim_disable: number;
  crc32: number;
}

export interface FirmwareFileMeta {
  filePath: string;
  size: number;
  maxSize: number;
  validSize: boolean;
  crc32: number;
  crc32Hex: string;
  sha256: string | null;
  chunks: number;
  version: string | null;
}

export interface FirmwareManifest {
  schemaVersion: number;
  version: string;
  releaseDate: string;
  minHostVersion: string;
  minBootloaderVersion: string;
  notesUrl: string;
  changelog: string;
  ota: {
    file: string;
    size: number;
    crc32: string;
    sha256: string;
    url: string;
  };
}

export interface FirmwareCheckResult {
  manifestUrl: string;
  manifest: FirmwareManifest;
  evaluation: {
    state: 'up-to-date' | 'ahead' | 'update-available' | 'incompatible' | 'unknown-device';
    updateAvailable: boolean;
    bootloaderCompatible: boolean;
    hostCompatible: boolean;
    canOta: boolean;
    currentVersion: string | null;
    latestVersion: string;
    reason: string;
  };
}

export interface OtaProgressEvent {
  stage: 'begin' | 'data' | 'commit' | 'done';
  sent: number;
  total: number;
  pct: number;
  speedBps: number;
  message: string;
}

export interface AppSettings {
  autoCheckUpdates: boolean;
  updateBaseUrl: string;
}

export interface AppRuntimeInfo {
  shellVersion: string;
  uiVersion: string;
  uiSource: 'embedded' | 'hot-bundle';
  platform: string;
  arch: string;
  dataDir: string;
  settings: AppSettings;
}

export interface HostManifest {
  schemaVersion: number;
  releaseDate: string;
  notesUrl: string;
  releaseNotes: string;
  ui?: {
    version: string;
    minShellVersion: string;
    file: string;
    size: number;
    sha256: string;
    url: string;
  };
  shell?: {
    version: string;
    file: string;
    size: number;
    sha256: string;
    url: string;
    patches: Record<string, { file: string; size: number; sha256: string; url: string }>;
  };
}

export interface HostUpdateCheckResult {
  kind: 'up-to-date' | 'ui' | 'shell';
  currentShell: string;
  currentUi: string;
  targetVersion: string;
  downloadSize: number;
  isDeltaPatch: boolean;
  releaseNotes: string;
  notesUrl: string;
  manifest: HostManifest;
}

export interface HostUpdateProgress {
  stage: 'downloading' | 'verifying' | 'patching' | 'ready';
  pct: number;
  received: number;
  total: number;
  message: string;
}

export interface RawPacketEvent {
  dir: 'TX' | 'RX';
  cmd: number | null;
  len: number;
  hex: string;
  ts: number;
}

export interface ChartPoint {
  tLabel: string;
  u: number;
  i: number;
  p: number;
  t: number;
}

export const FLAGS = {
  OV: 1 << 0,
  OC: 1 << 1,
  OT: 1 << 2,
  ERR_INA226: 1 << 3,
  ERR_LM75: 1 << 4,
  ERR_FLASH: 1 << 5,
  LOG_ACTIVE: 1 << 6,
  USB_STREAM: 1 << 7,
  REV_CURRENT: 1 << 8,
  DEADBAND_NULL: 1 << 9,
  DISPLAY_HOLD: 1 << 10,
  LOG_PAUSED: 1 << 11,
} as const;
