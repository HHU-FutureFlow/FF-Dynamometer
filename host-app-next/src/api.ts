import { invoke } from '@tauri-apps/api/core';
import { listen, type UnlistenFn } from '@tauri-apps/api/event';
import { getCurrentWindow } from '@tauri-apps/api/window';
import { open, save } from '@tauri-apps/plugin-dialog';
import type {
  AppRuntimeInfo,
  AppSettings,
  ConnectionStatus,
  DeviceConfig,
  DeviceInfo,
  FirmwareCheckResult,
  FirmwareFileMeta,
  FirmwareManifest,
  HostUpdateCheckResult,
  HostUpdateProgress,
  LiveSample,
  LogInfo,
  LogRecord,
  OtaProgressEvent,
  PortEntry,
  RawPacketEvent,
} from './types';

export const win = {
  minimize: () => getCurrentWindow().minimize(),
  toggleMaximize: () => getCurrentWindow().toggleMaximize(),
  close: () => getCurrentWindow().close(),
  setTheme: (theme: 'light' | 'dark' | 'system') => invoke<void>('set_window_theme', { theme }),
};

export const api = {
  listPorts: () => invoke<PortEntry[]>('list_ports'),
  connect: (portPath: string, baudRate = 115200) =>
    invoke<ConnectionStatus>('connect_port', { portPath, baudRate }),
  disconnect: () => invoke<ConnectionStatus>('disconnect_port'),

  getInfo: () => invoke<DeviceInfo>('cmd_get_info'),
  getLive: () => invoke<LiveSample>('cmd_get_live'),
  setStream: (enabled: boolean) => invoke<boolean>('cmd_set_stream', { enabled }),
  energyReset: () => invoke<void>('cmd_energy_reset'),
  logInfo: () => invoke<LogInfo>('cmd_log_info'),
  downloadLogs: (startSeq: number, totalCount: number) =>
    invoke<LogRecord[]>('cmd_download_logs', { startSeq, totalCount }),
  clearLogs: () => invoke<void>('cmd_clear_logs'),
  getConfig: () => invoke<DeviceConfig>('cmd_get_config'),
  setConfig: (cfg: DeviceConfig) => invoke<void>('cmd_set_config', { cfg }),
  manual: (cmd: number, hexPayload: string) =>
    invoke<{ status: number; statusName: string; hex: string }>('cmd_manual', { cmd, hexPayload }),

  pickFirmware: async (): Promise<FirmwareFileMeta | null> => {
    const selected = await open({
      multiple: false,
      title: '选择 OTA 固件 (.bin)',
      filters: [{ name: 'Firmware', extensions: ['bin'] }],
    });
    if (!selected || typeof selected !== 'string') return null;
    return invoke<FirmwareFileMeta>('inspect_firmware', { filePath: selected });
  },
  inspectFirmware: (filePath: string) => invoke<FirmwareFileMeta>('inspect_firmware', { filePath }),
  startOta: (filePath: string, versionStr: string) =>
    invoke<[number, string]>('start_ota', { filePath, versionStr }),

  fwCheckUpdate: (deviceInfo: DeviceInfo | null) =>
    invoke<FirmwareCheckResult>('fw_check_update', { deviceInfo }),
  fwDownloadUpdate: (manifest: FirmwareManifest) =>
    invoke<FirmwareFileMeta>('fw_download_update', { manifest }),

  getAppInfo: () => invoke<AppRuntimeInfo>('get_app_info'),
  saveAppSettings: (settings: AppSettings) => invoke<AppSettings>('save_app_settings', { settings }),
  checkHostUpdate: () => invoke<HostUpdateCheckResult>('check_host_update'),
  applyUiHotUpdate: (ui: NonNullable<HostUpdateCheckResult['manifest']['ui']>) =>
    invoke<{ version: string; minShellVersion: string; sha256: string }>('apply_ui_hot_update', { ui }),
  applyShellDeltaUpdate: (shell: NonNullable<HostUpdateCheckResult['manifest']['shell']>) =>
    invoke<string>('apply_shell_delta_update', { shell }),
  restartToApplyShell: () => invoke<void>('restart_to_apply_shell'),
  reloadUi: () => invoke<void>('reload_ui'),
  rollbackUi: () => invoke<void>('rollback_ui'),
  openExternal: (url: string) => invoke<void>('open_external', { url }),

  exportFile: async (defaultName: string, content: string, ext: 'csv' | 'json'): Promise<boolean> => {
    const target = await save({
      defaultPath: defaultName,
      filters: [{ name: ext.toUpperCase(), extensions: [ext] }],
    });
    if (!target) return false;
    await invoke<void>('save_text_file', { filePath: target, content });
    return true;
  },

  onLive: (cb: (s: LiveSample) => void): Promise<UnlistenFn> => listen('serial:live', (e) => cb(e.payload as LiveSample)),
  onStatus: (cb: (s: ConnectionStatus) => void): Promise<UnlistenFn> => listen('serial:status', (e) => cb(e.payload as ConnectionStatus)),
  onRaw: (cb: (p: RawPacketEvent) => void): Promise<UnlistenFn> => listen('serial:raw', (e) => cb(e.payload as RawPacketEvent)),
  onLogsProgress: (cb: (p: { loaded: number; total: number; pct: number }) => void): Promise<UnlistenFn> =>
    listen('logs:progress', (e) => cb(e.payload as { loaded: number; total: number; pct: number })),
  onOtaProgress: (cb: (p: OtaProgressEvent) => void): Promise<UnlistenFn> =>
    listen('ota:progress', (e) => cb(e.payload as OtaProgressEvent)),
  onFwProgress: (cb: (p: { received: number; total: number; pct: number }) => void): Promise<UnlistenFn> =>
    listen('fw:progress', (e) => cb(e.payload as { received: number; total: number; pct: number })),
  onHostUpdateProgress: (cb: (p: HostUpdateProgress) => void): Promise<UnlistenFn> =>
    listen('host-update:progress', (e) => cb(e.payload as HostUpdateProgress)),
};
