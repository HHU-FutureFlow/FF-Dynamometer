'use strict';

const path = require('path');
const fs = require('fs');
const { app, BrowserWindow, ipcMain, dialog, nativeTheme, shell } = require('electron');
const proto = require('./protocol');
const { SerialManager } = require('./serial-manager');
const { inspectFirmwareFile, runOtaUpdate } = require('./ota-service');
const { AppUpdaterService } = require('./app-updater');
const { checkFirmwareUpdate, downloadAndVerifyFirmware } = require('./fw-update-service');
const { validateSafeUrl } = require('./update-utils');

let mainWindow = null;
let appUpdater = null;
const serial = new SerialManager();

function sendToRenderer(channel, data) {
  if (mainWindow && !mainWindow.isDestroyed()) {
    mainWindow.webContents.send(channel, data);
  }
}

serial.on('live', (data) => sendToRenderer('event:live', data));
serial.on('status', (data) => sendToRenderer('event:status', data));
serial.on('raw', (data) => sendToRenderer('event:raw', data));
serial.on('log', (data) => sendToRenderer('event:log', data));

function createWindow() {
  nativeTheme.themeSource = 'system';
  mainWindow = new BrowserWindow({
    width: 1360,
    height: 820,
    minWidth: 1024,
    minHeight: 660,
    backgroundColor: nativeTheme.shouldUseDarkColors ? '#141619' : '#f2f3f5',
    title: 'FF-Dynamometer',
    autoHideMenuBar: true,
    webPreferences: {
      preload: path.join(__dirname, 'preload.js'),
      contextIsolation: true,
      nodeIntegration: false,
      sandbox: true,
    },
  });

  mainWindow.loadFile(path.join(__dirname, '..', 'renderer', 'index.html'));
  mainWindow.on('closed', () => {
    mainWindow = null;
  });
}

// IPC Handlers
ipcMain.handle('theme:set', (_evt, source) => {
  if (source === 'dark' || source === 'light' || source === 'system') {
    nativeTheme.themeSource = source;
    if (mainWindow && !mainWindow.isDestroyed()) {
      mainWindow.setBackgroundColor(nativeTheme.shouldUseDarkColors ? '#141619' : '#f2f3f5');
    }
  }
  return { themeSource: nativeTheme.themeSource, shouldUseDarkColors: nativeTheme.shouldUseDarkColors };
});

ipcMain.handle('serial:listPorts', async () => serial.listPorts());

ipcMain.handle('serial:connect', async (_evt, { portPath, baudRate }) => {
  return serial.connect(portPath, baudRate || 115200);
});

ipcMain.handle('serial:disconnect', async () => {
  await serial.disconnect();
  return { connected: false };
});

ipcMain.handle('cmd:getInfo', async () => {
  const pl = await serial.sendCommand(proto.CMD.GET_INFO);
  if (pl[0] !== proto.STATUS.OK) {
    throw new Error(`GET_INFO 失败: ${proto.STATUS_NAMES[pl[0]] || pl[0]}`);
  }
  return proto.decodeInfo(pl);
});

ipcMain.handle('cmd:getLive', async () => {
  const pl = await serial.sendCommand(proto.CMD.GET_LIVE);
  if (pl[0] !== proto.STATUS.OK) {
    throw new Error(`GET_LIVE 失败: ${proto.STATUS_NAMES[pl[0]] || pl[0]}`);
  }
  return proto.decodeLive(pl);
});

ipcMain.handle('cmd:setStream', async (_evt, enabled) => {
  const pl = await serial.sendCommand(proto.CMD.STREAM_CTRL, Buffer.from([enabled ? 1 : 0]));
  if (pl[0] !== proto.STATUS.OK) {
    throw new Error(`STREAM_CTRL 失败: ${proto.STATUS_NAMES[pl[0]] || pl[0]}`);
  }
  return { ok: true, enabled: !!enabled };
});

ipcMain.handle('cmd:energyReset', async () => {
  const pl = await serial.sendCommand(proto.CMD.ENERGY_RESET);
  if (pl[0] !== proto.STATUS.OK) {
    throw new Error(`ENERGY_RESET 失败: ${proto.STATUS_NAMES[pl[0]] || pl[0]}`);
  }
  return { ok: true };
});

ipcMain.handle('cmd:logInfo', async () => {
  const pl = await serial.sendCommand(proto.CMD.LOG_INFO);
  if (pl[0] !== proto.STATUS.OK) {
    throw new Error(`LOG_INFO 失败: ${proto.STATUS_NAMES[pl[0]] || pl[0]}`);
  }
  return proto.decodeLogInfo(pl);
});

ipcMain.handle('cmd:downloadLogs', async (_evt, { startSeq, totalCount }) => {
  const target = Math.max(0, Math.min(proto.W25Q_LOG_MAX_RECORDS, totalCount | 0));
  const records = [];
  let cursor = startSeq >>> 0;

  while (records.length < target) {
    const batch = Math.min(15, target - records.length);
    const pl = await serial.sendCommand(
      proto.CMD.LOG_READ,
      proto.encodeLogReadPayload(cursor, batch),
      4000
    );
    if (pl[0] !== proto.STATUS.OK) {
      throw new Error(`LOG_READ 失败 @${cursor}: ${proto.STATUS_NAMES[pl[0]] || pl[0]}`);
    }
    const decoded = proto.decodeLogRead(pl);
    if (decoded.count === 0) break;
    records.push(...decoded.records);
    cursor = decoded.records[decoded.records.length - 1].seq + 1;
    sendToRenderer('event:logProgress', {
      loaded: records.length,
      total: target,
      pct: Math.min(100, Math.round((records.length / Math.max(1, target)) * 100)),
    });
    if (decoded.count < batch) break;
  }
  return records;
});

ipcMain.handle('cmd:clearLogs', async () => {
  const pl = await serial.sendCommand(proto.CMD.LOG_CLEAR, Buffer.alloc(0), 15000);
  if (pl[0] !== proto.STATUS.OK) {
    throw new Error(`LOG_CLEAR 失败: ${proto.STATUS_NAMES[pl[0]] || pl[0]}`);
  }
  return { ok: true };
});

ipcMain.handle('cmd:getConfig', async () => {
  const pl = await serial.sendCommand(proto.CMD.CFG_GET);
  if (pl[0] !== proto.STATUS.OK) {
    throw new Error(`CFG_GET 失败: ${proto.STATUS_NAMES[pl[0]] || pl[0]}`);
  }
  return proto.decodeConfig(pl).config;
});

ipcMain.handle('cmd:setConfig', async (_evt, cfg) => {
  const encoded = proto.encodeConfig(cfg);
  const pl = await serial.sendCommand(proto.CMD.CFG_SET, encoded, 3000);
  if (pl[0] !== proto.STATUS.OK) {
    throw new Error(`CFG_SET 失败: ${proto.STATUS_NAMES[pl[0]] || pl[0]}`);
  }
  return { ok: true };
});

ipcMain.handle('cmd:manual', async (_evt, { cmd, hexPayload }) => {
  const clean = String(hexPayload || '').replace(/[^0-9a-fA-F]/g, '');
  if (clean.length % 2 !== 0) {
    throw new Error('Hex 负载长度必须为偶数');
  }
  const pl = clean.length ? Buffer.from(clean, 'hex') : Buffer.alloc(0);
  const rsp = await serial.sendCommand(cmd & 0xFF, pl, 3000);
  return {
    status: rsp[0],
    statusName: proto.STATUS_NAMES[rsp[0]] || `0x${rsp[0].toString(16)}`,
    hex: Array.from(rsp).map((b) => b.toString(16).toUpperCase().padStart(2, '0')).join(' '),
  };
});

ipcMain.handle('file:pickFirmware', async () => {
  const res = await dialog.showOpenDialog(mainWindow, {
    title: '选择 FF-Dynamometer OTA 固件 (.bin)',
    filters: [{ name: 'Firmware Binary', extensions: ['bin'] }],
    properties: ['openFile'],
  });
  if (res.canceled || res.filePaths.length === 0) return null;
  return inspectFirmwareFile(res.filePaths[0]);
});

ipcMain.handle('ota:inspect', async (_evt, filePath) => inspectFirmwareFile(filePath));

ipcMain.handle('ota:start', async (_evt, { filePath, versionStr }) => {
  return runOtaUpdate(serial, filePath, versionStr, (p) => {
    sendToRenderer('event:otaProgress', p);
  });
});

// App info & OTA updates
ipcMain.handle('app:getInfo', async () => appUpdater.getAppInfo());

ipcMain.handle('update:saveSettings', async (_evt, partial) => {
  return appUpdater.updateSettings(partial);
});

ipcMain.handle('update:checkApp', async (_evt, opts) => {
  return appUpdater.checkForUpdates({ silent: Boolean(opts && opts.silent) });
});

ipcMain.handle('update:downloadApp', async () => appUpdater.downloadUpdate());

ipcMain.handle('update:installApp', async () => {
  appUpdater.quitAndInstall();
  return { ok: true };
});

ipcMain.handle('update:openExternal', async (_evt, url) => {
  const safe = validateSafeUrl(url);
  await shell.openExternal(safe);
  return { ok: true };
});

// Firmware cloud update check & verified download
ipcMain.handle('fw:checkUpdate', async (_evt, deviceInfo) => {
  const info = appUpdater.getAppInfo();
  return checkFirmwareUpdate({
    deviceInfo: deviceInfo || null,
    hostVersion: info.version,
    updateBaseUrl: info.settings.updateBaseUrl,
  });
});

ipcMain.handle('fw:downloadUpdate', async (_evt, manifest) => {
  const info = appUpdater.getAppInfo();
  const cacheDir = path.join(app.getPath('userData'), 'firmware-cache');
  return downloadAndVerifyFirmware({
    manifest,
    cacheDir,
    updateBaseUrl: info.settings.updateBaseUrl,
    onProgress: (p) => sendToRenderer('event:fwUpdateProgress', p),
  });
});

ipcMain.handle('file:export', async (_evt, { defaultName, content, format }) => {
  const ext = format === 'json' ? 'json' : 'csv';
  const res = await dialog.showSaveDialog(mainWindow, {
    title: `导出 ${ext.toUpperCase()} 数据`,
    defaultPath: defaultName || `ff-dynamometer-export.${ext}`,
    filters: [{ name: ext.toUpperCase(), extensions: [ext] }],
  });
  if (res.canceled || !res.filePath) return { canceled: true };
  fs.writeFileSync(res.filePath, content, 'utf8');
  return { canceled: false, filePath: res.filePath };
});

app.whenReady().then(() => {
  appUpdater = new AppUpdaterService({
    app,
    emitStatus: (status) => sendToRenderer('event:appUpdate', status),
  });
  createWindow();
  appUpdater.scheduleStartupCheck(3000);
  app.on('activate', () => {
    if (BrowserWindow.getAllWindows().length === 0) createWindow();
  });
});

app.on('window-all-closed', async () => {
  await serial.disconnect();
  if (process.platform !== 'darwin') app.quit();
});
