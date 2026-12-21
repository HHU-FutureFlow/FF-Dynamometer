import './styles.css';
import { api, win } from './api';
import { ScopeChart, Sparkline } from './charts';
import {
  FLAGS,
  type AppRuntimeInfo,
  type ChartPoint,
  type DeviceConfig,
  type DeviceInfo,
  type FirmwareCheckResult,
  type FirmwareFileMeta,
  type HostUpdateCheckResult,
  type LiveSample,
  type LogRecord,
} from './types';

const VIEW_ORDER = ['live', 'logs', 'config', 'ota', 'console'] as const;
type ViewId = (typeof VIEW_ORDER)[number];

const $ = <T extends HTMLElement = HTMLElement>(id: string) => document.getElementById(id) as T;
const $btn = (id: string) => document.getElementById(id) as HTMLButtonElement;

const state = {
  connected: false,
  streamOn: true,
  chartPaused: false,
  currentView: 'live' as ViewId,
  currentOtaPane: 'fw' as 'fw' | 'app',
  deviceInfo: null as DeviceInfo | null,
  appInfo: null as AppRuntimeInfo | null,
  fwCheck: null as FirmwareCheckResult | null,
  hostCheck: null as HostUpdateCheckResult | null,
  hostReadyKind: null as null | 'ui' | 'shell',
  otaFile: null as FirmwareFileMeta | null,
  histRecords: [] as LogRecord[],
  livePoints: [] as ChartPoint[],
  lastPoint: null as ChartPoint | null,
  cfg: defaultConfig(),
  cfgDirty: false,
  stats: { has: false, vMin: Infinity, vMax: 0, iMax: 0, pMax: 0, pSum: 0, cnt: 0 },
  rawLines: [] as string[],
};

function defaultConfig(): DeviceConfig {
  return {
    magic: 0x43464731,
    seq: 0,
    shunt_uohm: 500,
    v_gain_ppm: 1000000,
    v_offset_mv: 0,
    i_gain_ppm: 1000000,
    i_offset_ma: 0,
    ovp_mv: 34000,
    ocp_ma: 30000,
    otp_01c: 600,
    vp_min_mv: 10000,
    vp_max_mv: 29200,
    backlight_pct: 100,
    lcd_rotation: 0,
    lcd_invert: 1,
    lcd_bgr: 0,
    boot_anim_disable: 0,
    crc32: 0,
  };
}

function toast(msg: string, tone: 'info' | 'ok' | 'err' = 'info') {
  const el = document.createElement('div');
  el.className = `toast ${tone}`;
  el.textContent = msg;
  $('toast-container').appendChild(el);
  setTimeout(() => el.remove(), 3200);
}

function formatDuration(totalS: number): string {
  const s = Math.max(0, Math.floor(totalS));
  const h = String(Math.floor(s / 3600)).padStart(2, '0');
  const m = String(Math.floor((s % 3600) / 60)).padStart(2, '0');
  const sec = String(s % 60).padStart(2, '0');
  return `${h}:${m}:${sec}`;
}

function formatBytes(n: number): string {
  if (n < 1024) return `${n} B`;
  if (n < 1024 * 1024) return `${(n / 1024).toFixed(1)} KB`;
  return `${(n / (1024 * 1024)).toFixed(2)} MB`;
}

function setInlineStatus(el: HTMLElement, text: string, tone: 'ok' | 'err' | 'info' = 'info', autoHideMs = 0) {
  el.hidden = !text;
  el.textContent = text;
  el.dataset.tone = tone;
  if (autoHideMs > 0 && text) {
    setTimeout(() => {
      if (el.textContent === text) el.hidden = true;
    }, autoHideMs);
  }
}

// Charts & Sparklines
const sparkU = new Sparkline($<HTMLCanvasElement>('spark-u'), '--u');
const sparkI = new Sparkline($<HTMLCanvasElement>('spark-i'), '--i');
const sparkP = new Sparkline($<HTMLCanvasElement>('spark-p'), '--p');

function updateCursorBar(pt: ChartPoint | null, count: number) {
  const target = pt ?? state.lastPoint;
  $('cb-live-count').textContent = `N = ${count}`;
  if (!target) {
    $('cb-live-t').textContent = 't = --';
    $('cb-live-u').textContent = 'U = --';
    $('cb-live-i').textContent = 'I = --';
    $('cb-live-p').textContent = 'P = --';
    $('cb-live-tval').textContent = 'T = --';
    return;
  }
  $('cb-live-t').textContent = `t = ${target.tLabel}`;
  $('cb-live-u').textContent = `U = ${target.u.toFixed(3)} V`;
  $('cb-live-i').textContent = `I = ${target.i.toFixed(3)} A`;
  $('cb-live-p').textContent = `P = ${target.p.toFixed(2)} W`;
  $('cb-live-tval').textContent = `T = ${target.t.toFixed(1)} °C`;
}

const liveChart = new ScopeChart($<HTMLCanvasElement>('live-chart'), $('live-tooltip'), {
  enabled: { u: true, i: true, p: true, t: false },
  maxPoints: 300,
  emptyText: '未连接设备',
  smooth: true,
  livePulse: true,
  onCursor: updateCursorBar,
});

const histChart = new ScopeChart($<HTMLCanvasElement>('hist-chart'), $('hist-tooltip'), {
  enabled: { u: true, i: true, p: true, t: false },
  maxPoints: 0,
  emptyText: '尚未读取历史记录',
  smooth: true,
  interactiveZoom: true,
});

// Window Controls
$('btn-win-min').addEventListener('click', () => void win.minimize());
$('btn-win-max').addEventListener('click', () => void win.toggleMaximize());
$('btn-win-close').addEventListener('click', () => void win.close());

// Theme Toggle (preserves OS default when matching)
function currentResolvedTheme(): 'light' | 'dark' {
  const meta = document.querySelector<HTMLMetaElement>('meta[name="color-scheme"]');
  const c = meta?.content ?? 'light dark';
  if (c === 'dark' || c === 'light') return c;
  return window.matchMedia('(prefers-color-scheme: dark)').matches ? 'dark' : 'light';
}

function applyTheme(source: 'light' | 'dark' | 'system') {
  const meta = document.querySelector<HTMLMetaElement>('meta[name="color-scheme"]');
  if (meta) meta.content = source === 'system' ? 'light dark' : source;
  if (source === 'system') localStorage.removeItem('ff-color-scheme');
  else localStorage.setItem('ff-color-scheme', source);
  void win.setTheme(source);
  liveChart.invalidate();
  histChart.invalidate();
  sparkU.render();
  sparkI.render();
  sparkP.render();
}

$('btn-theme').addEventListener('click', () => {
  const target = currentResolvedTheme() === 'dark' ? 'light' : 'dark';
  const sys = window.matchMedia('(prefers-color-scheme: dark)').matches ? 'dark' : 'light';
  applyTheme(target === sys ? 'system' : target);
});

// Navigation with Spring Indicator + Directional View Transitions
function syncNavIndicator() {
  const idx = VIEW_ORDER.indexOf(state.currentView);
  const el = $('nav-indicator');
  el.style.transform = `translateY(${Math.max(0, idx) * 38}px)`;
}

function switchView(next: ViewId) {
  if (next === state.currentView) return;
  const oldIdx = VIEW_ORDER.indexOf(state.currentView);
  const newIdx = VIEW_ORDER.indexOf(next);
  const dir = newIdx >= oldIdx ? 'forward' : 'backward';
  state.currentView = next;

  const updateDOM = () => {
    for (const id of VIEW_ORDER) {
      const btn = $(`tab-${id}`);
      const panel = $(`view-${id}`);
      const active = id === next;
      btn.setAttribute('aria-selected', String(active));
      panel.hidden = !active;
    }
    syncNavIndicator();
    if (next === 'live') liveChart.invalidate();
    if (next === 'logs') histChart.invalidate();
  };

  const doc = document as Document & {
    startViewTransition?: (cb: { update: () => void; types?: string[] }) => unknown;
  };
  if (doc.startViewTransition && !window.matchMedia('(prefers-reduced-motion: reduce)').matches) {
    doc.startViewTransition({ update: updateDOM, types: [dir] });
  } else {
    updateDOM();
  }
}

for (const id of VIEW_ORDER) {
  $(`tab-${id}`).addEventListener('click', () => switchView(id));
}

function switchOtaPane(pane: 'fw' | 'app') {
  state.currentOtaPane = pane;
  $('subtab-ota-fw').setAttribute('aria-selected', String(pane === 'fw'));
  $('subtab-ota-app').setAttribute('aria-selected', String(pane === 'app'));
  $('ota-pane-fw').hidden = pane !== 'fw';
  $('ota-pane-app').hidden = pane !== 'app';
  $('seg-indicator').style.transform = pane === 'app' ? 'translateX(100%)' : 'translateX(0)';
}
$('subtab-ota-fw').addEventListener('click', () => switchOtaPane('fw'));
$('subtab-ota-app').addEventListener('click', () => switchOtaPane('app'));

// Global Connection State
function setConnectedUi(connected: boolean, portPath?: string | null) {
  state.connected = connected;
  $('conn-dot').classList.toggle('online', connected);
  $('btn-connect').textContent = connected ? '断开' : '连接';
  $('btn-connect').classList.toggle('pill-primary', !connected);
  $btn('btn-stream').disabled = !connected;
  $btn('btn-energy-reset').disabled = !connected;
  $btn('btn-log-info').disabled = !connected;
  $btn('btn-log-download').disabled = !connected;
  $btn('btn-log-clear').disabled = !connected;
  $btn('btn-cfg-read').disabled = !connected;
  $btn('btn-cfg-save').disabled = !connected;
  $btn('btn-manual-send').disabled = !connected;
  $btn('btn-ota-start').disabled = !connected || !state.otaFile?.validSize;

  const badge = $('global-state-badge');
  badge.dataset.state = connected ? 'online' : 'offline';
  $('global-state-text').textContent = connected ? (portPath ?? '在线') : '离线';

  liveChart.setEmptyText(connected ? '等待采样数据...' : '未连接设备');
  if (!connected) {
    state.deviceInfo = null;
    $('sb-fw').textContent = '--';
    $('sb-bl').textContent = '--';
    $('sb-flash').textContent = '--';
    $('sb-logs').textContent = '--';
    $('ov-fw-ver').textContent = '--';
  }
}

async function refreshPorts() {
  const sel = $<HTMLSelectElement>('port-select');
  const prev = sel.value;
  try {
    const ports = await api.listPorts();
    sel.innerHTML = '';
    if (ports.length === 0) {
      const opt = document.createElement('option');
      opt.value = '';
      opt.textContent = '未检测到设备';
      sel.appendChild(opt);
      return;
    }
    ports.sort((a, b) => Number(b.isLikelyDevice) - Number(a.isLikelyDevice));
    for (const p of ports) {
      const opt = document.createElement('option');
      opt.value = p.path;
      opt.textContent = p.isLikelyDevice ? `★ ${p.friendlyName}` : p.friendlyName;
      sel.appendChild(opt);
    }
    if (prev && ports.some((p) => p.path === prev)) sel.value = prev;
  } catch (err) {
    toast(`枚举串口失败: ${String(err)}`, 'err');
  }
}

$('btn-refresh-ports').addEventListener('click', () => void refreshPorts());

$('btn-connect').addEventListener('click', async () => {
  if (state.connected) {
    await api.disconnect();
    setConnectedUi(false);
    return;
  }
  const port = $<HTMLSelectElement>('port-select').value;
  if (!port) {
    toast('请选择串口', 'err');
    return;
  }
  try {
    const res = await api.connect(port, 115200);
    setConnectedUi(res.connected, res.portPath);
    state.streamOn = true;
    $('btn-stream').textContent = '暂停';
    const info = await api.getInfo();
    state.deviceInfo = info;
    $('sb-fw').textContent = info.fwVersion;
    $('sb-bl').textContent = info.blVersion;
    $('sb-flash').textContent = info.flashOk ? '正常' : '异常';
    $('sb-logs').textContent = info.logCount.toLocaleString();
    $('ov-fw-ver').textContent = info.fwVersion;
    const cfg = await api.getConfig();
    applyCfgToForm(cfg, false);
    await api.setStream(true);
    toast(`已连接 ${res.portPath}`, 'ok');
    if (state.appInfo?.settings.autoCheckUpdates) {
      void checkFwUpdateSilent();
    }
  } catch (err) {
    toast(String(err), 'err');
    await api.disconnect();
    setConnectedUi(false);
  }
});

$('btn-stream').addEventListener('click', async () => {
  const next = !state.streamOn;
  try {
    await api.setStream(next);
    state.streamOn = next;
    $('btn-stream').textContent = next ? '暂停' : '恢复';
  } catch (err) {
    toast(String(err), 'err');
  }
});

$('btn-energy-reset').addEventListener('click', async () => {
  try {
    await api.energyReset();
    state.stats = { has: false, vMin: Infinity, vMax: 0, iMax: 0, pMax: 0, pSum: 0, cnt: 0 };
    toast('已清零统计', 'ok');
  } catch (err) {
    toast(String(err), 'err');
  }
});

// Live Telemetry Render
function onLiveSample(s: LiveSample) {
  const u = s.voltageV;
  const i = s.currentA;
  const p = s.powerW;
  const t = s.tempC;

  $('live-u').textContent = u.toFixed(3);
  $('live-i').textContent = i.toFixed(3);
  $('live-p').textContent = p.toFixed(2);
  $('live-ah').textContent = `${s.ah.toFixed(3)} Ah`;
  $('live-wh').textContent = `${s.wh.toFixed(3)} Wh`;
  $('live-temp').textContent = `${t.toFixed(1)} °C`;
  $('live-uptime').textContent = formatDuration(s.uptimeS);
  $('live-seq').textContent = `#${s.logSeq}`;

  const rLoad = Math.abs(i) > 0.05 ? `${(u / Math.abs(i)).toFixed(2)} Ω` : '--';
  $('live-rload').textContent = rLoad;

  const vpMin = state.cfg.vp_min_mv / 1000;
  const vpMax = state.cfg.vp_max_mv / 1000;
  const vp = vpMax > vpMin ? Math.max(0, Math.min(100, Math.round(((u - vpMin) / (vpMax - vpMin)) * 100))) : 0;
  $('live-vp-bar').style.width = `${vp}%`;
  $('live-vp-text').textContent = `${vp}%`;

  const st = state.stats;
  st.has = true;
  if (u < st.vMin) st.vMin = u;
  if (u > st.vMax) st.vMax = u;
  if (Math.abs(i) > st.iMax) st.iMax = Math.abs(i);
  if (Math.abs(p) > st.pMax) st.pMax = Math.abs(p);
  st.pSum += p;
  st.cnt++;

  $('live-u-range').textContent = `${st.vMin.toFixed(2)} ~ ${st.vMax.toFixed(2)}`;
  $('live-i-max').textContent = `${st.iMax.toFixed(3)} A`;
  $('live-p-max').textContent = `${st.pMax.toFixed(2)} W`;
  $('live-p-avg').textContent = `均值 ${(st.pSum / st.cnt).toFixed(2)} W`;

  const isRev = (s.flags & FLAGS.REV_CURRENT) !== 0;
  const isDead = (s.flags & FLAGS.DEADBAND_NULL) !== 0;
  $('live-i-dir').textContent = isDead ? 'NULL' : isRev ? 'REV' : 'FWD';

  // LCD mirror
  $('mirror-page-label').textContent = s.uiPageName;
  $('lcd-u').textContent = u.toFixed(3);
  $('lcd-i').textContent = isDead ? 'NULL' : i.toFixed(3);
  $('lcd-p').textContent = isDead ? 'NULL' : p.toFixed(2);
  $('lcd-vp-fill').style.width = `${vp}%`;
  $('lcd-vp').textContent = `VP ${String(vp).padStart(3, '0')}%`;
  $('lcd-energy').textContent = `${s.ah.toFixed(2)}Ah ${s.wh.toFixed(1)}Wh`;
  $('lcd-temp').textContent = `${Math.round(t)}°C`;
  $('lcd-state').textContent = (s.flags & FLAGS.DISPLAY_HOLD) !== 0 ? 'HLD' : 'RUN';
  $('hw-key1').classList.toggle('pressed', s.key1Down);
  $('hw-key2').classList.toggle('pressed', s.key2Down);

  // Status LEDs
  const setFlag = (id: string, on: boolean, cls: string) => {
    const el = $(id);
    el.className = on ? `flag-led ${cls}` : 'flag-led';
  };
  setFlag('flag-ov', (s.flags & FLAGS.OV) !== 0, 'active-warn');
  setFlag('flag-oc', (s.flags & FLAGS.OC) !== 0, 'active-warn');
  setFlag('flag-ot', (s.flags & FLAGS.OT) !== 0, 'active-warn');
  setFlag('flag-rev', isRev, 'active-info');
  setFlag('flag-hld', (s.flags & FLAGS.DISPLAY_HOLD) !== 0, 'active-info');
  setFlag('flag-rec', (s.flags & FLAGS.LOG_ACTIVE) !== 0, 'active-ok');

  sparkU.push(u);
  sparkI.push(i);
  sparkP.push(p);

  if (!state.chartPaused) {
    const pt: ChartPoint = { tLabel: `${s.uptimeS.toFixed(1)}s`, u, i, p, t };
    state.lastPoint = pt;
    state.livePoints.push(pt);
    if (state.livePoints.length > 3600) state.livePoints.shift();
    liveChart.pushPoint(pt);
    updateCursorBar(null, state.livePoints.length);
  }
}

// Oscilloscope controls
document.querySelectorAll<HTMLButtonElement>('.ch-btn').forEach((btn) => {
  btn.addEventListener('click', () => {
    const ch = btn.dataset.ch as 'u' | 'i' | 'p' | 't';
    const next = btn.getAttribute('aria-pressed') !== 'true';
    btn.setAttribute('aria-pressed', String(next));
    liveChart.setChannel(ch, next);
  });
});

$('chart-window').addEventListener('change', (e) => {
  liveChart.setWindow(Number((e.target as HTMLSelectElement).value));
});

$('btn-chart-smooth').addEventListener('click', () => {
  const btn = $('btn-chart-smooth');
  const next = btn.getAttribute('aria-pressed') !== 'true';
  btn.setAttribute('aria-pressed', String(next));
  liveChart.setSmooth(next);
  histChart.setSmooth(next);
});

$('btn-chart-pause').addEventListener('click', () => {
  state.chartPaused = !state.chartPaused;
  $('btn-chart-pause').textContent = state.chartPaused ? '继续' : '暂停';
});

$('btn-chart-clear').addEventListener('click', () => {
  state.livePoints = [];
  state.lastPoint = null;
  liveChart.clear();
  sparkU.clear();
  sparkI.clear();
  sparkP.clear();
});

$('btn-export-live').addEventListener('click', async () => {
  if (state.livePoints.length === 0) return toast('暂无数据', 'info');
  const rows = ['t,voltage_v,current_a,power_w,temp_c', ...state.livePoints.map((p) => `${p.tLabel},${p.u},${p.i},${p.p},${p.t}`)];
  const saved = await api.exportFile('ff-powermeter-live.csv', rows.join('\n'), 'csv');
  if (saved) toast('已导出 CSV', 'ok');
});

// History Logs
async function refreshLogInfo() {
  try {
    const info = await api.logInfo();
    $('log-oldest').textContent = String(info.oldestSeq);
    $('log-newest').textContent = String(info.newestSeq);
    $('log-count').textContent = info.count.toLocaleString();
    $('log-usage').textContent = `${((info.count / Math.max(1, info.capacity)) * 100).toFixed(1)}%`;
    $('sb-logs').textContent = info.count.toLocaleString();
    $<HTMLInputElement>('log-start').value = String(info.oldestSeq);
  } catch (err) {
    toast(String(err), 'err');
  }
}

$('btn-log-info').addEventListener('click', () => void refreshLogInfo());

function renderLogTable(records: LogRecord[], query = '') {
  const q = query.trim().toLowerCase();
  const filtered = q
    ? records.filter((r) => `${r.seq} ${r.voltageV.toFixed(3)} ${r.currentA.toFixed(3)}`.includes(q))
    : records;
  const tbody = $('log-table-body');
  if (filtered.length === 0) {
    tbody.innerHTML = '<tr><td colspan="6" class="empty-cell">无匹配记录</td></tr>';
    return;
  }
  const slice = filtered.slice(0, 1500);
  tbody.innerHTML = slice
    .map(
      (r) =>
        `<tr><td>${r.seq}</td><td class="num">${r.uptimeS.toFixed(1)}</td><td class="num">${r.voltageV.toFixed(3)}</td>` +
        `<td class="num">${r.currentA.toFixed(3)}</td><td class="num">${r.powerW.toFixed(2)}</td><td class="num">${r.tempC.toFixed(1)}</td></tr>`,
    )
    .join('');
}

$('btn-log-download').addEventListener('click', async () => {
  const start = Number($<HTMLInputElement>('log-start').value) || 0;
  const limit = Number($<HTMLInputElement>('log-limit').value) || 300;
  $('log-progress-wrap').hidden = false;
  $<HTMLProgressElement>('log-progress-bar').value = 0;
  $('log-progress-text').textContent = '读取中...';
  try {
    const records = await api.downloadLogs(start, limit);
    state.histRecords = records;
    $('hist-loaded-label').textContent = `已加载 ${records.length.toLocaleString()} 条 · 滚轮缩放 / 拖拽平移 / 双击重置`;
    histChart.setData(records.map((r) => ({ tLabel: `${r.uptimeS.toFixed(1)}s`, u: r.voltageV, i: r.currentA, p: r.powerW, t: r.tempC })));
    renderLogTable(records, $<HTMLInputElement>('log-search').value);
    $btn('btn-log-export-csv').disabled = records.length === 0;
    $btn('btn-log-export-json').disabled = records.length === 0;
    $('log-progress-text').textContent = `完成 (${records.length})`;
  } catch (err) {
    $('log-progress-text').textContent = String(err);
    toast(String(err), 'err');
  }
});

$('log-search').addEventListener('input', (e) => {
  renderLogTable(state.histRecords, (e.target as HTMLInputElement).value);
});

$('btn-log-export-csv').addEventListener('click', async () => {
  const rows = [
    'seq,uptime_s,voltage_v,current_a,power_w,temp_c',
    ...state.histRecords.map((r) => `${r.seq},${r.uptimeS},${r.voltageV},${r.currentA},${r.powerW},${r.tempC}`),
  ];
  if (await api.exportFile('ff-powermeter-logs.csv', rows.join('\n'), 'csv')) toast('已导出 CSV', 'ok');
});

$('btn-log-export-json').addEventListener('click', async () => {
  if (await api.exportFile('ff-powermeter-logs.json', JSON.stringify(state.histRecords, null, 2), 'json')) toast('已导出 JSON', 'ok');
});

const clearDialog = $<HTMLDialogElement>('dialog-clear-flash');
if (!('closedBy' in HTMLDialogElement.prototype)) {
  clearDialog.addEventListener('click', (event) => {
    if (event.target !== clearDialog) return;
    const rect = clearDialog.getBoundingClientRect();
    const inside = event.clientY >= rect.top && event.clientY <= rect.bottom && event.clientX >= rect.left && event.clientX <= rect.right;
    if (!inside) clearDialog.close();
  });
}

$('btn-log-clear').addEventListener('click', () => clearDialog.showModal());
clearDialog.addEventListener('close', async () => {
  if (clearDialog.returnValue !== 'confirm') return;
  $('log-progress-wrap').hidden = false;
  $('log-progress-text').textContent = '正在清空（约 10~30 秒，请勿断开 USB）...';
  try {
    await api.clearLogs();
    state.histRecords = [];
    histChart.clear();
    renderLogTable([]);
    $('log-progress-text').textContent = '已清空';
    toast('历史记录已清空', 'ok');
    void refreshLogInfo();
  } catch (err) {
    toast(String(err), 'err');
  }
});

// Config
function applyCfgToForm(cfg: DeviceConfig, dirty: boolean) {
  state.cfg = { ...cfg };
  state.cfgDirty = dirty;
  $('cfg-dirty-flag').hidden = !dirty;
  $('cfg-seq-badge').textContent = `SEQ ${cfg.seq}`;
  $<HTMLInputElement>('cfg-shunt').value = String(cfg.shunt_uohm);
  $<HTMLInputElement>('cfg-vg').value = String(cfg.v_gain_ppm);
  $<HTMLInputElement>('cfg-vo').value = String(cfg.v_offset_mv);
  $<HTMLInputElement>('cfg-ig').value = String(cfg.i_gain_ppm);
  $<HTMLInputElement>('cfg-io').value = String(cfg.i_offset_ma);
  $<HTMLInputElement>('cfg-ovp').value = (cfg.ovp_mv / 1000).toFixed(1);
  $<HTMLInputElement>('cfg-ocp').value = (cfg.ocp_ma / 1000).toFixed(1);
  $<HTMLInputElement>('cfg-otp').value = (cfg.otp_01c / 10).toFixed(1);
  $<HTMLInputElement>('cfg-vpmin').value = (cfg.vp_min_mv / 1000).toFixed(1);
  $<HTMLInputElement>('cfg-vpmax').value = (cfg.vp_max_mv / 1000).toFixed(1);
  $<HTMLInputElement>('cfg-bl').value = String(cfg.backlight_pct);
  $('cfg-bl-val').textContent = `${cfg.backlight_pct}%`;
  $<HTMLInputElement>('cfg-rot').checked = cfg.lcd_rotation !== 0;
  $<HTMLInputElement>('cfg-inv').checked = cfg.lcd_invert !== 0;
  $<HTMLInputElement>('cfg-bgr').checked = cfg.lcd_bgr !== 0;
  $<HTMLInputElement>('cfg-boot-anim-disable').checked = cfg.boot_anim_disable !== 0;
}

function readCfgFromForm(): DeviceConfig {
  return {
    ...state.cfg,
    shunt_uohm: Math.max(1, Math.round(Number($<HTMLInputElement>('cfg-shunt').value) || 500)),
    v_gain_ppm: Math.max(1, Math.round(Number($<HTMLInputElement>('cfg-vg').value) || 1000000)),
    v_offset_mv: Math.round(Number($<HTMLInputElement>('cfg-vo').value) || 0),
    i_gain_ppm: Math.max(1, Math.round(Number($<HTMLInputElement>('cfg-ig').value) || 1000000)),
    i_offset_ma: Math.round(Number($<HTMLInputElement>('cfg-io').value) || 0),
    ovp_mv: Math.round((Number($<HTMLInputElement>('cfg-ovp').value) || 34) * 1000),
    ocp_ma: Math.round((Number($<HTMLInputElement>('cfg-ocp').value) || 30) * 1000),
    otp_01c: Math.round((Number($<HTMLInputElement>('cfg-otp').value) || 60) * 10),
    vp_min_mv: Math.round((Number($<HTMLInputElement>('cfg-vpmin').value) || 10) * 1000),
    vp_max_mv: Math.round((Number($<HTMLInputElement>('cfg-vpmax').value) || 29.2) * 1000),
    backlight_pct: Math.round(Number($<HTMLInputElement>('cfg-bl').value) || 100),
    lcd_rotation: $<HTMLInputElement>('cfg-rot').checked ? 1 : 0,
    lcd_invert: $<HTMLInputElement>('cfg-inv').checked ? 1 : 0,
    lcd_bgr: $<HTMLInputElement>('cfg-bgr').checked ? 1 : 0,
    boot_anim_disable: $<HTMLInputElement>('cfg-boot-anim-disable').checked ? 1 : 0,
  };
}

$('cfg-form').addEventListener('input', () => {
  state.cfgDirty = true;
  $('cfg-dirty-flag').hidden = false;
  $('cfg-bl-val').textContent = `${$<HTMLInputElement>('cfg-bl').value}%`;
});

$('btn-cfg-read').addEventListener('click', async () => {
  try {
    applyCfgToForm(await api.getConfig(), false);
    setInlineStatus($('cfg-status-msg'), '已读取', 'ok', 2500);
  } catch (err) {
    setInlineStatus($('cfg-status-msg'), String(err), 'err');
  }
});

$('btn-cfg-defaults').addEventListener('click', () => applyCfgToForm(defaultConfig(), true));

$('btn-cfg-save').addEventListener('click', async () => {
  try {
    await api.setConfig(readCfgFromForm());
    applyCfgToForm(await api.getConfig(), false);
    setInlineStatus($('cfg-status-msg'), '已保存', 'ok', 3000);
  } catch (err) {
    setInlineStatus($('cfg-status-msg'), String(err), 'err');
  }
});

// Device Firmware OTA
function showOtaFile(meta: FirmwareFileMeta) {
  state.otaFile = meta;
  $('ota-dropzone').dataset.hasFile = 'true';
  $('ota-file-name').textContent = meta.filePath.split(/[\\/]/).pop() ?? meta.filePath;
  $('ota-path-display').textContent = meta.filePath;
  const badge = $('ota-file-badge');
  badge.hidden = false;
  badge.dataset.tone = meta.validSize ? 'ok' : 'err';
  badge.textContent = meta.validSize ? '可用' : '超出 60 KB';
  $('ota-size').textContent = formatBytes(meta.size);
  $('ota-crc').textContent = meta.crc32Hex;
  $('ota-chunks').textContent = String(meta.chunks);
  if (meta.version) $<HTMLInputElement>('ota-version').value = meta.version;
  $btn('btn-ota-start').disabled = !state.connected || !meta.validSize;
  $('ota-hint').textContent = !meta.validSize ? '文件超出 60 KB 上限' : state.connected ? '点击「开始升级」' : '请先连接设备';
}

function appendOtaLog(line: string) {
  const el = $('ota-log');
  if (el.querySelector('.log-empty')) el.innerHTML = '';
  const row = document.createElement('div');
  row.textContent = `[${new Date().toLocaleTimeString()}] ${line}`;
  el.appendChild(row);
  el.scrollTop = el.scrollHeight;
}

$('btn-ota-pick').addEventListener('click', async () => {
  const meta = await api.pickFirmware();
  if (meta) showOtaFile(meta);
});
$('btn-ota-log-clear').addEventListener('click', () => {
  $('ota-log').innerHTML = '<div class="log-empty">暂无日志</div>';
});

$('btn-ota-start').addEventListener('click', async () => {
  if (!state.otaFile?.validSize) return;
  $btn('btn-ota-start').disabled = true;
  document.querySelectorAll('.ota-step').forEach((s) => s.classList.remove('active', 'done'));
  try {
    await api.startOta(state.otaFile.filePath, $<HTMLInputElement>('ota-version').value);
    toast('升级已提交，设备即将重启', 'ok');
  } catch (err) {
    appendOtaLog(`失败: ${String(err)}`);
    toast(String(err), 'err');
  } finally {
    $btn('btn-ota-start').disabled = !state.connected || !state.otaFile?.validSize;
  }
});

async function checkFwUpdateSilent() {
  try {
    const res = await api.fwCheckUpdate(state.deviceInfo);
    state.fwCheck = res;
    const badge = $('fwu-badge');
    const ev = res.evaluation;
    $('fwu-desc').textContent = ev.reason;
    $('btn-fw-notes').hidden = false;
    $('btn-fw-download').hidden = !(ev.updateAvailable && ev.canOta);
    $('subtab-fw-dot').hidden = !ev.updateAvailable;
    if (ev.updateAvailable) $('ota-nav-badge').hidden = false;
    badge.dataset.tone = ev.state === 'update-available' ? 'info' : ev.state === 'up-to-date' ? 'ok' : ev.state === 'incompatible' ? 'warn' : 'neutral';
    badge.textContent = ev.state === 'update-available' ? `v${ev.latestVersion}` : ev.state === 'up-to-date' ? '最新' : ev.state === 'incompatible' ? '不兼容' : '已检测';
  } catch (_) {}
}

$('btn-fw-check').addEventListener('click', async () => {
  $('fwu-desc').textContent = '检查中...';
  try {
    const res = await api.fwCheckUpdate(state.deviceInfo);
    state.fwCheck = res;
    $('fwu-desc').textContent = res.evaluation.reason;
    $('btn-fw-notes').hidden = false;
    $('btn-fw-download').hidden = !(res.evaluation.updateAvailable && res.evaluation.canOta);
    const badge = $('fwu-badge');
    badge.dataset.tone = res.evaluation.updateAvailable ? 'info' : 'ok';
    badge.textContent = res.evaluation.updateAvailable ? `v${res.evaluation.latestVersion}` : '最新';
  } catch (err) {
    $('fwu-badge').dataset.tone = 'err';
    $('fwu-badge').textContent = '失败';
    $('fwu-desc').textContent = String(err);
  }
});
$('btn-fw-notes').addEventListener('click', () => {
  if (state.fwCheck) void api.openExternal(state.fwCheck.manifest.notesUrl);
});
$('btn-fw-download').addEventListener('click', async () => {
  if (!state.fwCheck) return;
  $('fwu-progress').hidden = false;
  try {
    const meta = await api.fwDownloadUpdate(state.fwCheck.manifest);
    showOtaFile(meta);
    toast(`已下载 v${state.fwCheck.manifest.version}`, 'ok');
  } catch (err) {
    toast(String(err), 'err');
  } finally {
    $('fwu-progress').hidden = true;
  }
});

// Dual-Layer Host Updates
async function loadAppInfo() {
  const info = await api.getAppInfo();
  state.appInfo = info;
  $('sb-app-ver').textContent = `v${info.uiVersion}`;
  $('ov-shell-ver').textContent = `v${info.shellVersion}`;
  $('ov-ui-ver').textContent = `v${info.uiVersion}`;
  $('ov-ui-src').textContent = info.uiSource === 'hot-bundle' ? '热更新' : '内置';
  $('au-mode-tag').textContent = info.uiSource === 'hot-bundle' ? 'UI 热更已激活' : '内置界面';
  $('btn-app-rollback').hidden = info.uiSource !== 'hot-bundle';
  $<HTMLInputElement>('upd-auto-check').checked = info.settings.autoCheckUpdates;
  $<HTMLInputElement>('upd-base-url').value = info.settings.updateBaseUrl;
}

$('btn-sidebar-ver').addEventListener('click', () => {
  switchView('ota');
  switchOtaPane('app');
});

$('btn-app-check').addEventListener('click', async () => {
  $('au-status').textContent = '检查中...';
  $('btn-app-action').hidden = true;
  try {
    const res = await api.checkHostUpdate();
    state.hostCheck = res;
    state.hostReadyKind = null;
    $('btn-app-notes').hidden = false;
    const badge = $('au-badge');
    if (res.kind === 'up-to-date') {
      badge.dataset.tone = 'ok';
      badge.textContent = '最新';
      $('au-status').textContent = `已是最新 (壳 v${res.currentShell} / 界面 v${res.currentUi})`;
      $('subtab-app-dot').hidden = true;
      $('sb-app-upd-pill').hidden = true;
    } else if (res.kind === 'ui') {
      badge.dataset.tone = 'info';
      badge.textContent = `界面 v${res.targetVersion}`;
      $('au-status').textContent = `发现轻量界面更新 (${formatBytes(res.downloadSize)})，无需下载安装包或重启`;
      $('btn-app-action').hidden = false;
      $('btn-app-action').textContent = '热更新界面';
      $('subtab-app-dot').hidden = false;
      $('sb-app-upd-pill').hidden = false;
      $('ota-nav-badge').hidden = false;
    } else {
      badge.dataset.tone = 'info';
      badge.textContent = `主程序 v${res.targetVersion}`;
      $('au-status').textContent = res.isDeltaPatch
        ? `发现增量补丁 (${formatBytes(res.downloadSize)})，无需完整安装包`
        : `发现新主程序 (${formatBytes(res.downloadSize)})，自动原地替换`;
      $('btn-app-action').hidden = false;
      $('btn-app-action').textContent = '下载更新';
      $('subtab-app-dot').hidden = false;
      $('sb-app-upd-pill').hidden = false;
      $('ota-nav-badge').hidden = false;
    }
  } catch (err) {
    $('au-badge').dataset.tone = 'err';
    $('au-badge').textContent = '失败';
    $('au-status').textContent = String(err);
  }
});

$('btn-app-action').addEventListener('click', async () => {
  if (state.hostReadyKind === 'ui') {
    await api.reloadUi();
    return;
  }
  if (state.hostReadyKind === 'shell') {
    await api.restartToApplyShell();
    return;
  }
  const check = state.hostCheck;
  if (!check) return;
  $('au-progress').hidden = false;
  $btn('btn-app-action').disabled = true;
  try {
    if (check.kind === 'ui' && check.manifest.ui) {
      await api.applyUiHotUpdate(check.manifest.ui);
      state.hostReadyKind = 'ui';
      $('btn-app-action').textContent = '重载生效';
      toast('界面更新已就绪', 'ok');
    } else if (check.kind === 'shell' && check.manifest.shell) {
      await api.applyShellDeltaUpdate(check.manifest.shell);
      state.hostReadyKind = 'shell';
      $('btn-app-action').textContent = '重启完成更新';
      toast('更新已就绪', 'ok');
    }
  } catch (err) {
    toast(String(err), 'err');
    $('au-status').textContent = String(err);
  } finally {
    $btn('btn-app-action').disabled = false;
  }
});

$('btn-app-notes').addEventListener('click', () => {
  if (state.hostCheck) void api.openExternal(state.hostCheck.notesUrl);
});

$('btn-app-rollback').addEventListener('click', async () => {
  try {
    await api.rollbackUi();
  } catch (err) {
    toast(String(err), 'err');
  }
});

$('form-update-settings').addEventListener('submit', async (e) => {
  e.preventDefault();
  try {
    const saved = await api.saveAppSettings({
      autoCheckUpdates: $<HTMLInputElement>('upd-auto-check').checked,
      updateBaseUrl: $<HTMLInputElement>('upd-base-url').value.trim(),
    });
    if (state.appInfo) state.appInfo.settings = saved;
    setInlineStatus($('upd-settings-msg'), '已保存', 'ok', 2500);
  } catch (err) {
    setInlineStatus($('upd-settings-msg'), String(err), 'err');
  }
});
$('btn-upd-reset').addEventListener('click', () => {
  $<HTMLInputElement>('upd-base-url').value = '';
});

// Protocol Console
$('btn-console-clear').addEventListener('click', () => {
  state.rawLines = [];
  $('console-log').textContent = '就绪。';
});
$('btn-manual-send').addEventListener('click', async () => {
  const cmd = parseInt($<HTMLSelectElement>('manual-cmd').value, 16);
  const hex = $<HTMLInputElement>('manual-hex').value;
  try {
    const res = await api.manual(cmd, hex);
    toast(`0x${cmd.toString(16).toUpperCase()} → ${res.statusName}`, 'ok');
  } catch (err) {
    toast(String(err), 'err');
  }
});

// Event Listeners
async function init() {
  syncNavIndicator();
  await loadAppInfo();
  await refreshPorts();

  await api.onLive(onLiveSample);
  await api.onStatus((s) => setConnectedUi(s.connected, s.portPath));
  await api.onLogsProgress((p) => {
    $<HTMLProgressElement>('log-progress-bar').value = p.pct;
    $('log-progress-text').textContent = `${p.pct}% (${p.loaded}/${p.total})`;
  });
  await api.onOtaProgress((p) => {
    $<HTMLProgressElement>('ota-progress-bar').value = p.pct;
    $('ota-progress-text').textContent = `${p.pct}% · ${(p.speedBps / 1024).toFixed(1)} KB/s`;
    $('ota-hint').textContent = p.message;
    appendOtaLog(p.message);
    const order = ['begin', 'data', 'commit', 'done'];
    const cur = order.indexOf(p.stage);
    document.querySelectorAll<HTMLElement>('.ota-step').forEach((el) => {
      const idx = order.indexOf(el.dataset.step ?? '');
      el.classList.toggle('done', idx < cur || p.stage === 'done');
      el.classList.toggle('active', idx === cur && p.stage !== 'done');
    });
  });
  await api.onFwProgress((p) => {
    $<HTMLProgressElement>('fwu-progress').value = p.pct;
  });
  await api.onHostUpdateProgress((p) => {
    $<HTMLProgressElement>('au-progress').value = p.pct;
    $('au-status').textContent = p.message;
  });
  await api.onRaw((pkt) => {
    if ($<HTMLInputElement>('chk-hide-stream').checked && pkt.cmd === 0x82) return;
    const t = new Date(pkt.ts).toLocaleTimeString();
    state.rawLines.push(`[${t}] ${pkt.dir} (${pkt.len}B) ${pkt.hex}`);
    if (state.rawLines.length > 200) state.rawLines.shift();
    $('console-log').textContent = state.rawLines.join('\n');
    $('console-log').scrollTop = $('console-log').scrollHeight;
  });
}

void init();
