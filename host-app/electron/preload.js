'use strict';

const { contextBridge, ipcRenderer, webUtils } = require('electron');

contextBridge.exposeInMainWorld('ffApi', {
  getPathForFile: (file) => webUtils.getPathForFile(file),
  setNativeTheme: (source) => ipcRenderer.invoke('theme:set', source),
  // Connection
  listPorts: () => ipcRenderer.invoke('serial:listPorts'),
  connect: (portPath, baudRate) => ipcRenderer.invoke('serial:connect', { portPath, baudRate }),
  disconnect: () => ipcRenderer.invoke('serial:disconnect'),

  // Device commands
  getInfo: () => ipcRenderer.invoke('cmd:getInfo'),
  getLive: () => ipcRenderer.invoke('cmd:getLive'),
  setStream: (enabled) => ipcRenderer.invoke('cmd:setStream', enabled),
  energyReset: () => ipcRenderer.invoke('cmd:energyReset'),
  getLogInfo: () => ipcRenderer.invoke('cmd:logInfo'),
  downloadLogs: (startSeq, totalCount) => ipcRenderer.invoke('cmd:downloadLogs', { startSeq, totalCount }),
  clearLogs: () => ipcRenderer.invoke('cmd:clearLogs'),
  getConfig: () => ipcRenderer.invoke('cmd:getConfig'),
  setConfig: (cfg) => ipcRenderer.invoke('cmd:setConfig', cfg),
  sendManualCmd: (cmd, hexPayload) => ipcRenderer.invoke('cmd:manual', { cmd, hexPayload }),

  // OTA & files
  pickFirmwareFile: () => ipcRenderer.invoke('file:pickFirmware'),
  inspectFirmwareFile: (filePath) => ipcRenderer.invoke('ota:inspect', filePath),
  startOta: (filePath, versionStr) => ipcRenderer.invoke('ota:start', { filePath, versionStr }),
  exportData: (defaultName, content, format) => ipcRenderer.invoke('file:export', { defaultName, content, format }),

  // App & firmware update checks
  getAppInfo: () => ipcRenderer.invoke('app:getInfo'),
  saveUpdateSettings: (partial) => ipcRenderer.invoke('update:saveSettings', partial),
  checkAppUpdate: (opts) => ipcRenderer.invoke('update:checkApp', opts),
  downloadAppUpdate: () => ipcRenderer.invoke('update:downloadApp'),
  installAppUpdate: () => ipcRenderer.invoke('update:installApp'),
  openExternalUrl: (url) => ipcRenderer.invoke('update:openExternal', url),
  checkFirmwareUpdate: (deviceInfo) => ipcRenderer.invoke('fw:checkUpdate', deviceInfo),
  downloadFirmwareUpdate: (manifest) => ipcRenderer.invoke('fw:downloadUpdate', manifest),

  // Events
  onLive: (cb) => {
    const h = (_e, data) => cb(data);
    ipcRenderer.on('event:live', h);
    return () => ipcRenderer.removeListener('event:live', h);
  },
  onStatus: (cb) => {
    const h = (_e, data) => cb(data);
    ipcRenderer.on('event:status', h);
    return () => ipcRenderer.removeListener('event:status', h);
  },
  onRaw: (cb) => {
    const h = (_e, data) => cb(data);
    ipcRenderer.on('event:raw', h);
    return () => ipcRenderer.removeListener('event:raw', h);
  },
  onLog: (cb) => {
    const h = (_e, data) => cb(data);
    ipcRenderer.on('event:log', h);
    return () => ipcRenderer.removeListener('event:log', h);
  },
  onLogProgress: (cb) => {
    const h = (_e, data) => cb(data);
    ipcRenderer.on('event:logProgress', h);
    return () => ipcRenderer.removeListener('event:logProgress', h);
  },
  onOtaProgress: (cb) => {
    const h = (_e, data) => cb(data);
    ipcRenderer.on('event:otaProgress', h);
    return () => ipcRenderer.removeListener('event:otaProgress', h);
  },
  onAppUpdate: (cb) => {
    const h = (_e, data) => cb(data);
    ipcRenderer.on('event:appUpdate', h);
    return () => ipcRenderer.removeListener('event:appUpdate', h);
  },
  onFwUpdateProgress: (cb) => {
    const h = (_e, data) => cb(data);
    ipcRenderer.on('event:fwUpdateProgress', h);
    return () => ipcRenderer.removeListener('event:fwUpdateProgress', h);
  },
});
