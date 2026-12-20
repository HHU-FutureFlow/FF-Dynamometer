'use strict';

const { contextBridge, ipcRenderer, webUtils } = require('electron');

contextBridge.exposeInMainWorld('ffApi', {
  getPathForFile: (file) => webUtils.getPathForFile(file),
  // Connection
  listPorts: () => ipcRenderer.invoke('serial:listPorts'),
  getSerialSupport: () => ipcRenderer.invoke('serial:support'),
  connect: (portPath, baudRate) => ipcRenderer.invoke('serial:connect', { portPath, baudRate }),
  disconnect: () => ipcRenderer.invoke('serial:disconnect'),
  setMockScenario: (scenario) => ipcRenderer.invoke('mock:scenario', scenario),
  setMockPage: (page) => ipcRenderer.invoke('mock:page', page),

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
});
