'use strict';

const fs = require('fs');
const path = require('path');
const {
  compareSemver,
  validateSafeUrl,
  getDownloadBaseUrl,
  resolveAssetDownloadUrl,
  resolveUpdateMode,
  pickPlatformAssetKey,
  readUpdaterMeta,
  parseLatestReleaseManifest,
} = require('./update-utils');

const SETTINGS_FILE = 'app-settings.json';
const DEFAULT_SETTINGS = Object.freeze({
  autoCheckUpdates: true,
  updateBaseUrl: '',
});

function loadSettings(userDataPath) {
  try {
    const file = path.join(userDataPath, SETTINGS_FILE);
    if (!fs.existsSync(file)) return { ...DEFAULT_SETTINGS };
    const raw = JSON.parse(fs.readFileSync(file, 'utf8'));
    let updateBaseUrl = '';
    try {
      updateBaseUrl = validateSafeUrl(raw.updateBaseUrl || '', { allowEmpty: true });
    } catch (_) {
      updateBaseUrl = '';
    }
    return {
      autoCheckUpdates: raw.autoCheckUpdates !== false,
      updateBaseUrl,
    };
  } catch (_) {
    return { ...DEFAULT_SETTINGS };
  }
}

function saveSettings(userDataPath, partial) {
  const current = loadSettings(userDataPath);
  const next = {
    autoCheckUpdates:
      partial && typeof partial.autoCheckUpdates === 'boolean'
        ? partial.autoCheckUpdates
        : current.autoCheckUpdates,
    updateBaseUrl:
      partial && typeof partial.updateBaseUrl === 'string'
        ? validateSafeUrl(partial.updateBaseUrl, { allowEmpty: true })
        : current.updateBaseUrl,
  };
  fs.mkdirSync(userDataPath, { recursive: true });
  fs.writeFileSync(path.join(userDataPath, SETTINGS_FILE), `${JSON.stringify(next, null, 2)}\n`, 'utf8');
  return next;
}

class AppUpdaterService {
  constructor({ app, emitStatus }) {
    this.app = app;
    this.emitStatus = emitStatus;
    this.meta = readUpdaterMeta(process.resourcesPath);
    this.mode = resolveUpdateMode({
      isPackaged: app.isPackaged,
      platform: process.platform,
      env: process.env,
      macSigned: this.meta.macSigned,
    });
    this.settings = loadSettings(app.getPath('userData'));
    this.autoUpdater = null;
    this.autoUpdaterWired = false;
    this.lastState = {
      state: 'idle',
      mode: this.mode,
      currentVersion: app.getVersion(),
      version: null,
      releaseNotes: '',
      releaseUrl: null,
      downloadUrl: null,
      progress: 0,
      error: null,
    };
  }

  getAppInfo() {
    return {
      version: this.app.getVersion(),
      platform: process.platform,
      arch: process.arch,
      isPackaged: this.app.isPackaged,
      updateMode: this.mode,
      settings: { ...this.settings },
      updateState: { ...this.lastState },
    };
  }

  updateSettings(partial) {
    this.settings = saveSettings(this.app.getPath('userData'), partial);
    if (this.autoUpdater && this.mode === 'auto') {
      this._applyFeedUrl();
    }
    return { ...this.settings };
  }

  _emit(patch) {
    this.lastState = { ...this.lastState, ...patch, mode: this.mode, currentVersion: this.app.getVersion() };
    if (this.emitStatus) this.emitStatus(this.lastState);
    return this.lastState;
  }

  _applyFeedUrl() {
    if (!this.autoUpdater) return;
    if (this.settings.updateBaseUrl) {
      this.autoUpdater.setFeedURL({
        provider: 'generic',
        url: this.settings.updateBaseUrl,
      });
    }
  }

  _ensureAutoUpdater() {
    if (this.autoUpdaterWired) return this.autoUpdater;
    const { autoUpdater } = require('electron-updater');
    autoUpdater.autoDownload = false;
    autoUpdater.autoInstallOnAppQuit = true;
    autoUpdater.logger = null;
    this.autoUpdater = autoUpdater;
    this._applyFeedUrl();

    autoUpdater.on('checking-for-update', () => {
      this._emit({ state: 'checking', error: null, progress: 0 });
    });
    autoUpdater.on('update-available', (info) => {
      this._emit({
        state: 'available',
        version: info?.version || null,
        releaseNotes: typeof info?.releaseNotes === 'string' ? info.releaseNotes : '',
        releaseUrl: info?.version
          ? `https://github.com/HHU-FutureFlow/FF-Dynamometer/releases/tag/v${info.version}`
          : null,
        error: null,
      });
    });
    autoUpdater.on('update-not-available', (info) => {
      this._emit({
        state: 'up-to-date',
        version: info?.version || this.app.getVersion(),
        error: null,
      });
    });
    autoUpdater.on('download-progress', (p) => {
      this._emit({
        state: 'downloading',
        progress: Math.max(0, Math.min(100, Math.round(p?.percent || 0))),
      });
    });
    autoUpdater.on('update-downloaded', (info) => {
      this._emit({
        state: 'downloaded',
        version: info?.version || this.lastState.version,
        progress: 100,
        error: null,
      });
    });
    autoUpdater.on('error', (err) => {
      this._emit({
        state: 'error',
        error: err ? err.message : '更新检查失败',
      });
    });

    this.autoUpdaterWired = true;
    return autoUpdater;
  }

  async _checkExternalManifest({ silent = false } = {}) {
    this._emit({ state: 'checking', error: null, progress: 0 });
    const base = getDownloadBaseUrl(this.settings.updateBaseUrl);
    const url = `${base}/latest-release.json`;
    const controller = new AbortController();
    const timer = setTimeout(() => controller.abort(), 10000);
    try {
      const res = await fetch(url, {
        signal: controller.signal,
        headers: { 'Accept': 'application/json', 'Cache-Control': 'no-cache' },
      });
      if (!res.ok) {
        throw new Error(`HTTP ${res.status}`);
      }
      const manifest = parseLatestReleaseManifest(await res.json());
      const assetKey = pickPlatformAssetKey({
        platform: process.platform,
        arch: process.arch,
        env: process.env,
      });
      const asset = assetKey ? manifest.assets[assetKey] : null;
      const downloadUrl = asset ? resolveAssetDownloadUrl(asset, this.settings.updateBaseUrl) : manifest.notesUrl;
      const cmp = compareSemver(manifest.version, this.app.getVersion());
      if (cmp > 0) {
        return this._emit({
          state: 'available',
          version: manifest.version,
          releaseNotes: manifest.releaseNotes,
          releaseUrl: manifest.notesUrl,
          downloadUrl,
          error: null,
        });
      }
      return this._emit({
        state: 'up-to-date',
        version: manifest.version,
        releaseNotes: manifest.releaseNotes,
        releaseUrl: manifest.notesUrl,
        downloadUrl: null,
        error: null,
      });
    } catch (err) {
      if (silent) {
        return this._emit({ state: 'idle', error: null });
      }
      return this._emit({
        state: 'error',
        error: err.name === 'AbortError' ? '检查更新超时' : `检查更新失败: ${err.message}`,
      });
    } finally {
      clearTimeout(timer);
    }
  }

  async checkForUpdates({ silent = false } = {}) {
    if (this.mode === 'auto') {
      try {
        const updater = this._ensureAutoUpdater();
        await updater.checkForUpdates();
        return this.lastState;
      } catch (err) {
        if (silent) {
          return this._emit({ state: 'idle', error: null });
        }
        return this._emit({
          state: 'error',
          error: err ? err.message : '检查更新失败',
        });
      }
    }
    return this._checkExternalManifest({ silent });
  }

  async downloadUpdate() {
    if (this.mode !== 'auto') {
      throw new Error('当前运行模式不支持原地自动下载，请点击前往下载新版');
    }
    const updater = this._ensureAutoUpdater();
    this._emit({ state: 'downloading', progress: 0, error: null });
    await updater.downloadUpdate();
    return this.lastState;
  }

  quitAndInstall() {
    if (this.mode !== 'auto' || !this.autoUpdater) {
      throw new Error('当前运行模式不支持自动安装更新');
    }
    this.autoUpdater.quitAndInstall();
  }

  scheduleStartupCheck(delayMs = 3000) {
    if (!this.settings.autoCheckUpdates) return;
    if (this.mode === 'dev') return;
    setTimeout(() => {
      this.checkForUpdates({ silent: true }).catch(() => {});
    }, delayMs);
  }
}

module.exports = { AppUpdaterService, loadSettings, saveSettings };
