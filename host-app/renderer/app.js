'use strict';

(() => {
  const FLAGS = {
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
  };

  const state = {
    connected: false,
    streamOn: true,
    chartPaused: false,
    cfgDirty: false,
    cfg: {
      vp_min_mv: 10000,
      vp_max_mv: 29200,
      ovp_mv: 34000,
      ocp_ma: 30000,
      otp_01c: 600,
      backlight_pct: 100,
      lcd_rotation: 0,
      lcd_invert: 1,
      lcd_bgr: 0,
      boot_anim_disable: 0,
      shunt_uohm: 500,
      v_gain_ppm: 1000000,
      v_offset_mv: 0,
      i_gain_ppm: 1000000,
      i_offset_ma: 0,
      seq: 0,
    },
    stats: {
      has: false,
      vMin: Infinity,
      vMax: 0,
      iMax: 0,
      pMax: 0,
      pSum: 0,
      cnt: 0,
    },
    histRecords: [],
    otaFile: null,
    rawLines: [],
    lastPoint: null,
    appInfo: null,
    appUpdate: null,
    deviceInfo: null,
    fwUpdate: null,
  };

  const $ = (id) => document.getElementById(id);

  function updateCursorBar(pt, count) {
    const target = pt || state.lastPoint;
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

  // Charts
  const liveChart = new window.ScopeChart($('live-chart'), $('live-tooltip'), {
    enabled: { u: true, i: true, p: true, t: false },
    maxPoints: 300,
    emptyText: '未连接设备 — 请在顶部选择串口并点击连接',
    onCursor: (pt, count) => updateCursorBar(pt, count),
  });

  const histChart = new window.ScopeChart($('hist-chart'), $('hist-tooltip'), {
    enabled: { u: true, i: true, p: true, t: false },
    maxPoints: 0,
    emptyText: '尚未读取 W25Q80 历史记录',
  });

  function toast(message, type = 'info') {
    const el = document.createElement('div');
    el.className = `toast ${type}`;
    el.textContent = message;
    $('toast-container').appendChild(el);
    setTimeout(() => {
      el.style.opacity = '0';
      el.style.transition = 'opacity 0.2s ease';
      setTimeout(() => el.remove(), 220);
    }, 3000);
  }

  function fmtUptime(s) {
    const sec = Math.max(0, Math.floor(s));
    const h = String(Math.floor(sec / 3600)).padStart(2, '0');
    const m = String(Math.floor((sec % 3600) / 60)).padStart(2, '0');
    const rem = String(sec % 60).padStart(2, '0');
    return `${h}:${m}:${rem}`;
  }

  function fmtResistance(vMv, iMa) {
    const absI = Math.abs(iMa);
    if (absI < 10) return 'OPEN';
    const r = vMv / absI;
    if (r >= 1000) return `${(r / 1000).toFixed(2)} kΩ`;
    if (r >= 1) return `${r.toFixed(2)} Ω`;
    return `${Math.round(r * 1000)} mΩ`;
  }

  function fmtPower(absW) {
    if (absW >= 1000) return absW.toFixed(1);
    if (absW >= 10) return absW.toFixed(2);
    return absW.toFixed(3);
  }

  function setGlobalBadge(code, text) {
    const badge = $('global-state-badge');
    badge.dataset.state = code;
    $('global-state-text').textContent = text;
  }

  // ==================== Navigation & Sliding Indicator ====================
  const navTabs = Array.from(document.querySelectorAll('.nav-item[role="tab"]'));
  const navIndicator = $('nav-indicator');
  const viewPanels = Array.from(document.querySelectorAll('.panel[role="tabpanel"]'));

  function moveNavIndicator(tab) {
    if (!navIndicator || !tab) return;
    navIndicator.style.transform = `translateY(${tab.offsetTop}px)`;
    navIndicator.style.height = `${tab.offsetHeight}px`;
  }

  function switchView(viewName, focusTab = false) {
    let activeTab = null;
    for (const tab of navTabs) {
      const sel = tab.dataset.view === viewName;
      tab.setAttribute('aria-selected', String(sel));
      tab.tabIndex = sel ? 0 : -1;
      if (sel) {
        activeTab = tab;
        if (focusTab) tab.focus();
      }
    }
    moveNavIndicator(activeTab);
    for (const panel of viewPanels) {
      panel.hidden = panel.id !== `view-${viewName}`;
    }
    if (viewName === 'live') requestAnimationFrame(() => liveChart.render());
    if (viewName === 'logs') requestAnimationFrame(() => histChart.render());
  }

  navTabs.forEach((tab, idx) => {
    tab.tabIndex = idx === 0 ? 0 : -1;
    tab.addEventListener('click', () => switchView(tab.dataset.view));
    tab.addEventListener('keydown', (e) => {
      let next = -1;
      if (e.key === 'ArrowDown' || e.key === 'ArrowRight') next = (idx + 1) % navTabs.length;
      else if (e.key === 'ArrowUp' || e.key === 'ArrowLeft') next = (idx - 1 + navTabs.length) % navTabs.length;
      else if (e.key === 'Home') next = 0;
      else if (e.key === 'End') next = navTabs.length - 1;
      if (next >= 0) {
        e.preventDefault();
        switchView(navTabs[next].dataset.view, true);
      }
    });
  });

  // Position sidebar indicator cleanly on initial load and resize
  moveNavIndicator(navTabs[0]);
  window.addEventListener('resize', () => {
    const active = navTabs.find((t) => t.getAttribute('aria-selected') === 'true') || navTabs[0];
    moveNavIndicator(active);
  });

  // ==================== Color Scheme Toggle ====================
  const metaScheme = document.querySelector('meta[name="color-scheme"]');
  const mqlDark = window.matchMedia('(prefers-color-scheme: dark)');

  function currentResolvedScheme() {
    const c = metaScheme.content;
    if (c === 'dark' || c === 'light') return c;
    return mqlDark.matches ? 'dark' : 'light';
  }

  function applyThemeMeta(val) {
    metaScheme.content = val;
    if (window.ffApi.setNativeTheme) {
      window.ffApi.setNativeTheme(val === 'light dark' ? 'system' : val);
    }
    requestAnimationFrame(() => {
      liveChart.render();
      histChart.render();
    });
  }

  // Sync Electron native window frame with persisted theme on load
  if (metaScheme.content === 'dark' || metaScheme.content === 'light') {
    if (window.ffApi.setNativeTheme) window.ffApi.setNativeTheme(metaScheme.content);
  }

  $('btn-theme').addEventListener('click', () => {
    const target = currentResolvedScheme() === 'dark' ? 'light' : 'dark';
    const sys = mqlDark.matches ? 'dark' : 'light';
    try {
      if (target === sys) localStorage.removeItem('ff-color-scheme');
      else localStorage.setItem('ff-color-scheme', target);
    } catch (_) {}
    applyThemeMeta(target === sys ? 'light dark' : target);
  });

  mqlDark.addEventListener('change', () => {
    liveChart.render();
    histChart.render();
  });

  // ==================== Connection & Device State ====================
  function setConnectedUi(connected, portPath) {
    state.connected = connected;

    const btnConn = $('btn-connect');
    btnConn.textContent = connected ? '断开连接' : '连接设备';
    btnConn.className = connected ? 'ctrl' : 'ctrl ctrl-primary';
    $('conn-dot').classList.toggle('online', connected);

    $('port-select').disabled = connected;
    $('btn-refresh-ports').disabled = connected;
    $('btn-stream').disabled = !connected;
    $('btn-energy-reset').disabled = !connected;
    $('btn-log-info').disabled = !connected;
    $('btn-log-clear').disabled = !connected;
    $('btn-log-download').disabled = !connected;
    $('btn-cfg-read').disabled = !connected;
    $('btn-cfg-save').disabled = !connected;
    $('btn-manual-send').disabled = !connected;
    $('btn-ota-start').disabled = !connected || !state.otaFile || !state.otaFile.validSize;
    if (state.otaFile && state.otaFile.validSize && $('ota-progress-wrap').dataset.state !== 'running' && $('ota-progress-wrap').dataset.state !== 'done') {
      setOtaRunState(connected ? 'ready' : 'idle', connected ? '固件与设备已就绪，点击「开始升级」执行 OTA' : '固件已就绪，请先在顶部连接设备');
    }

    if (!connected) {
      state.deviceInfo = null;
      setGlobalBadge('offline', 'OFFLINE');
      $('sb-conn').textContent = '未连接';
      $('sb-fw').textContent = '--';
      $('sb-bl').textContent = '--';
      $('sb-flash').textContent = '--';
      $('sb-logs').textContent = '--';
      liveChart.setEmptyText('未连接设备 — 请在顶部选择串口并点击连接');
      $('ota-nav-badge').hidden = true;
    } else {
      setGlobalBadge('run', 'ONLINE');
      $('sb-conn').textContent = `${portPath || 'USB'} · 115200 8N1`;
      liveChart.setEmptyText('等待采样数据...');
    }
  }

  async function refreshPorts() {
    try {
      const ports = await window.ffApi.listPorts();
      const sel = $('port-select');
      const prev = sel.value;
      sel.innerHTML = '';
      if (ports.length === 0) {
        const opt = document.createElement('option');
        opt.value = '';
        opt.textContent = '未检测到串口设备';
        sel.appendChild(opt);
        return;
      }
      for (const p of ports) {
        const opt = document.createElement('option');
        opt.value = p.path;
        opt.textContent = `${p.isLikelyDevice ? '* ' : ''}${p.path} — ${p.friendlyName}`;
        sel.appendChild(opt);
      }
      if (prev && Array.from(sel.options).some((o) => o.value === prev)) {
        sel.value = prev;
      } else {
        const best = ports.find((p) => p.isLikelyDevice) || ports[0];
        if (best) sel.value = best.path;
      }
    } catch (err) {
      toast(`刷新串口失败: ${err.message}`, 'err');
    }
  }

  async function connectOrDisconnect() {
    if (state.connected) {
      await window.ffApi.disconnect();
      setConnectedUi(false, null);
      toast('已断开设备连接', 'info');
      return;
    }
    const portPath = $('port-select').value;
    if (!portPath) return toast('请先选择串口设备', 'warn');

    try {
      const res = await window.ffApi.connect(portPath, 115200);
      setConnectedUi(true, res.portPath);
      resetSessionStats();
      toast(`已连接 ${res.portPath}`, 'ok');

      const info = await window.ffApi.getInfo();
      state.deviceInfo = info;
      $('sb-fw').textContent = info.fwVersion;
      $('sb-bl').textContent = info.blVersion;
      $('sb-flash').textContent = info.flashOk ? info.jedecHex : 'ERR';
      $('sb-logs').textContent = String(info.logCount);

      if (state.appInfo && state.appInfo.settings && state.appInfo.settings.autoCheckUpdates) {
        checkCloudFirmware({ silent: true });
      }

      const cfg = await window.ffApi.getConfig();
      applyCfgToForm(cfg);

      const logInfo = await window.ffApi.getLogInfo();
      renderLogInfo(logInfo);

      state.streamOn = true;
      $('btn-stream').textContent = '停止采样';
      await window.ffApi.setStream(true);
    } catch (err) {
      setConnectedUi(false, null);
      toast(`连接失败: ${err.message}`, 'err');
    }
  }

  $('btn-refresh-ports').addEventListener('click', refreshPorts);
  $('btn-connect').addEventListener('click', connectOrDisconnect);

  $('btn-stream').addEventListener('click', async () => {
    try {
      state.streamOn = !state.streamOn;
      await window.ffApi.setStream(state.streamOn);
      $('btn-stream').textContent = state.streamOn ? '停止采样' : '开始采样';
      toast(state.streamOn ? '已开启 10 Hz 数据流' : '已暂停设备数据流', 'info');
    } catch (err) {
      toast(err.message, 'err');
    }
  });

  // ==================== Live Telemetry ====================
  function resetSessionStats() {
    state.stats = { has: false, vMin: Infinity, vMax: 0, iMax: 0, pMax: 0, pSum: 0, cnt: 0 };
    $('live-u-range').textContent = 'MIN -- / MAX --';
    $('live-i-max').textContent = '0.000 A';
    $('live-p-max').textContent = '0.00 W';
    $('live-p-avg').textContent = 'AVG 0.00 W';
  }

  function updateLiveUi(d) {
    const absI = Math.abs(d.currentMa);
    const absP = Math.abs(d.powerMw);
    const isNull = absI < 10;

    if (!state.stats.has) {
      state.stats.has = true;
      state.stats.vMin = d.voltageMv;
      state.stats.vMax = d.voltageMv;
    } else {
      if (d.voltageMv < state.stats.vMin) state.stats.vMin = d.voltageMv;
      if (d.voltageMv > state.stats.vMax) state.stats.vMax = d.voltageMv;
    }
    if (absI > state.stats.iMax) state.stats.iMax = absI;
    if (absP > state.stats.pMax) state.stats.pMax = absP;
    state.stats.pSum += absP;
    state.stats.cnt++;

    const pAvgW = state.stats.pSum / state.stats.cnt / 1000;
    const span = Math.max(1, state.cfg.vp_max_mv - state.cfg.vp_min_mv);
    const vpPct = Math.max(0, Math.min(100, Math.round(((d.voltageMv - state.cfg.vp_min_mv) * 100) / span)));

    // DMM readouts
    $('live-u').textContent = d.voltageV.toFixed(3);
    $('live-u-range').textContent = `MIN ${(state.stats.vMin / 1000).toFixed(2)} / MAX ${(state.stats.vMax / 1000).toFixed(2)}`;
    $('live-vp-bar').style.width = `${vpPct}%`;
    $('live-vp-text').textContent = `VP ${String(vpPct).padStart(3, '0')}%`;

    $('live-i').textContent = d.currentA.toFixed(3);
    $('live-i-dir').textContent = isNull ? 'NULL' : d.currentMa > 0 ? 'FWD ->' : '<- REV';
    $('live-i-max').textContent = `${(state.stats.iMax / 1000).toFixed(3)} A`;
    $('live-ah').textContent = `${d.ah.toFixed(3)} Ah`;

    $('live-p').textContent = fmtPower(d.powerW);
    $('live-p-avg').textContent = `AVG ${pAvgW.toFixed(2)} W`;
    $('live-p-max').textContent = `${(state.stats.pMax / 1000).toFixed(2)} W`;
    $('live-wh').textContent = `${d.wh.toFixed(3)} Wh`;

    // Aux table
    $('live-temp').textContent = `${d.tempC.toFixed(1)} °C`;
    $('live-rload').textContent = fmtResistance(d.voltageMv, d.currentMa);
    $('live-uptime').textContent = fmtUptime(d.uptimeS);
    $('live-seq').textContent = `#${d.logSeq}`;
    $('sb-logs').textContent = String(d.logSeq + 1);

    // Flags
    const f = d.flags;
    const isOv = (f & FLAGS.OV) !== 0;
    const isOc = (f & FLAGS.OC) !== 0;
    const isOt = (f & FLAGS.OT) !== 0;
    const isRev = (f & FLAGS.REV_CURRENT) !== 0;
    const isHld = (f & FLAGS.DISPLAY_HOLD) !== 0;
    const isRec = (f & FLAGS.LOG_ACTIVE) !== 0;
    const isErr = (f & (FLAGS.ERR_INA226 | FLAGS.ERR_LM75)) !== 0;

    $('flag-ov').className = `flag-led ${isOv ? 'active-warn' : ''}`;
    $('flag-oc').className = `flag-led ${isOc ? 'active-warn' : ''}`;
    $('flag-ot').className = `flag-led ${isOt ? 'active-warn' : ''}`;
    $('flag-rev').className = `flag-led ${isRev ? 'active-info' : ''}`;
    $('flag-hld').className = `flag-led ${isHld ? 'active-warn' : ''}`;
    $('flag-rec').className = `flag-led ${isRec ? 'active-ok' : ''}`;

    if (isErr) setGlobalBadge('err', 'ERR');
    else if (isOv || isOc || isOt) setGlobalBadge('cau', 'CAU');
    else if (isHld) setGlobalBadge('cau', 'HLD');
    else setGlobalBadge('run', 'RUN');

    // LCD Preview
    $('mirror-page-label').textContent = d.uiPageName;
    $('lcd-u').textContent = d.voltageV.toFixed(3);
    $('lcd-i').textContent = isNull ? 'NULL' : (absI / 1000).toFixed(3);
    $('lcd-p').textContent = isNull ? 'NULL' : fmtPower(absP / 1000);
    $('lcd-t1').textContent = isNull ? '' : d.currentMa > 0 ? '>>>' : '<<<';
    $('lcd-t1').style.color = d.currentMa >= 0 ? '#3cbf7f' : '#e5a93c';
    $('lcd-t2').textContent = (isErr || isOv || isOc || isOt) ? '!' : 'USB';
    $('lcd-t2').style.color = isErr ? '#e5635d' : (isOv || isOc || isOt) ? '#e0a63a' : '#58a6ff';
    $('lcd-t3').textContent = isOc ? 'OC' : isOv ? 'OV' : isOt ? 'OT' : isRec ? 'REC' : 'PAU';
    $('lcd-t3').style.color = (isOc || isOv) ? '#e0a63a' : isOt ? '#e5a93c' : isRec ? '#3cbf7f' : '#e0a63a';
    $('lcd-vp-fill').style.width = `${vpPct}%`;
    $('lcd-vp').textContent = `VP ${String(vpPct).padStart(3, '0')}%`;
    $('lcd-energy').textContent = `${d.ah.toFixed(2)}Ah ${d.wh.toFixed(1)}Wh`;
    $('lcd-temp').textContent = `${Math.round(d.tempC)}°C`;
    $('lcd-state').textContent = isErr ? 'ERR' : isHld ? 'HLD' : (isOv || isOc || isOt) ? 'CAU' : 'RUN';
    $('lcd-state').style.color = isErr ? '#e5635d' : (isHld || isOv || isOc || isOt) ? '#e0a63a' : '#3cbf7f';
    $('hw-key1').classList.toggle('pressed', d.key1Down);
    $('hw-key2').classList.toggle('pressed', d.key2Down);

    // Chart update
    const pt = {
      tLabel: `${d.uptimeS.toFixed(1)}s`,
      u: d.voltageV,
      i: d.currentA,
      p: d.powerW,
      t: d.tempC,
    };
    state.lastPoint = pt;
    if (!state.chartPaused) {
      liveChart.pushPoint(pt);
      if (liveChart.hoverIdx < 0) {
        updateCursorBar(pt, liveChart._visibleData().length);
      }
    }
  }

  $('btn-energy-reset').addEventListener('click', async () => {
    try {
      await window.ffApi.energyReset();
      resetSessionStats();
      toast('已清零累计电量与统计峰值', 'ok');
    } catch (err) {
      toast(err.message, 'err');
    }
  });

  for (const btn of document.querySelectorAll('.ch-btn')) {
    btn.addEventListener('click', () => {
      const next = btn.getAttribute('aria-pressed') !== 'true';
      btn.setAttribute('aria-pressed', String(next));
      liveChart.setChannel(btn.dataset.ch, next);
    });
  }

  $('chart-window').addEventListener('change', (e) => {
    liveChart.setWindow(Number(e.target.value));
    updateCursorBar(null, liveChart._visibleData().length);
  });

  $('btn-chart-pause').addEventListener('click', () => {
    state.chartPaused = !state.chartPaused;
    $('btn-chart-pause').textContent = state.chartPaused ? '继续' : '暂停';
  });

  $('btn-chart-clear').addEventListener('click', () => {
    state.lastPoint = null;
    liveChart.clear();
  });

  $('btn-export-live').addEventListener('click', async () => {
    if (liveChart.points.length === 0) return toast('当前没有可导出的实时数据', 'warn');
    const rows = ['time,voltage_V,current_A,power_W,temp_C'];
    for (const p of liveChart.points) {
      rows.push(`${p.tLabel},${p.u.toFixed(3)},${p.i.toFixed(3)},${p.p.toFixed(3)},${p.t.toFixed(1)}`);
    }
    const res = await window.ffApi.exportData('ff-live-wave.csv', rows.join('\n'), 'csv');
    if (!res.canceled) toast(`已导出至 ${res.filePath}`, 'ok');
  });

  // ==================== History Logs ====================
  function renderLogInfo(info) {
    $('log-oldest').textContent = info.count > 0 ? `#${info.oldestSeq}` : '--';
    $('log-newest').textContent = info.count > 0 ? `#${info.newestSeq}` : '--';
    $('log-count').textContent = info.count.toLocaleString();
    const pct = ((info.count / info.capacity) * 100).toFixed(1);
    $('log-usage').textContent = `${pct}%`;
    $('log-start').value = Math.max(0, info.newestSeq - Math.min(info.count, 300) + 1);
    $('log-limit').value = Math.min(info.count || 300, 300);
    $('sb-logs').textContent = String(info.count);
  }

  function renderLogTable() {
    const q = $('log-search').value.trim().toLowerCase();
    const tbody = $('log-table-body');
    const filtered = !q
      ? state.histRecords
      : state.histRecords.filter((r) =>
          String(r.seq).includes(q) ||
          r.voltageV.toFixed(3).includes(q) ||
          r.currentA.toFixed(3).includes(q)
        );
    if (filtered.length === 0) {
      tbody.innerHTML = '<tr><td colspan="6" class="empty-cell">无匹配记录</td></tr>';
      return;
    }
    const maxRows = 400;
    const slice = filtered.slice(0, maxRows);
    tbody.innerHTML = slice.map((r) => `
      <tr>
        <td>#${r.seq}</td>
        <td class="num">${r.uptimeS.toFixed(1)}</td>
        <td class="num">${r.voltageV.toFixed(3)}</td>
        <td class="num">${r.currentA.toFixed(3)}</td>
        <td class="num">${r.powerW.toFixed(2)}</td>
        <td class="num">${r.tempC.toFixed(1)}</td>
      </tr>
    `).join('') + (filtered.length > maxRows
      ? `<tr><td colspan="6" class="empty-cell">已显示前 ${maxRows} 条，共 ${filtered.length} 条（导出可获取全部）</td></tr>`
      : '');
  }

  $('btn-log-info').addEventListener('click', async () => {
    try {
      renderLogInfo(await window.ffApi.getLogInfo());
      toast('已刷新 W25Q80 索引', 'ok');
    } catch (err) {
      toast(err.message, 'err');
    }
  });

  $('btn-log-download').addEventListener('click', async () => {
    const startSeq = Number($('log-start').value) || 0;
    const limit = Math.max(1, Number($('log-limit').value) || 100);
    $('log-progress-wrap').hidden = false;
    $('log-progress-bar').style.width = '0%';
    $('log-progress-text').textContent = '0%';
    $('btn-log-download').disabled = true;
    try {
      const recs = await window.ffApi.downloadLogs(startSeq, limit);
      state.histRecords = recs;
      $('btn-log-export-csv').disabled = recs.length === 0;
      $('btn-log-export-json').disabled = recs.length === 0;
      $('hist-loaded-label').textContent = `已加载 ${recs.length} 条`;
      histChart.setData(recs.map((r) => ({
        tLabel: `#${r.seq}`,
        u: r.voltageV,
        i: r.currentA,
        p: r.powerW,
        t: r.tempC,
      })));
      renderLogTable();
      toast(`已读取 ${recs.length} 条历史记录`, 'ok');
    } catch (err) {
      toast(`读取失败: ${err.message}`, 'err');
    } finally {
      $('btn-log-download').disabled = !state.connected;
    }
  });

  $('log-search').addEventListener('input', renderLogTable);

  const clearDialog = $('dialog-clear-flash');
  $('btn-log-clear').addEventListener('click', () => {
    clearDialog.showModal();
  });

  clearDialog.addEventListener('close', async () => {
    const action = clearDialog.returnValue;
    clearDialog.returnValue = '';
    if (action !== 'confirm') return;
    try {
      await window.ffApi.clearLogs();
      state.histRecords = [];
      histChart.clear();
      renderLogTable();
      renderLogInfo(await window.ffApi.getLogInfo());
      $('btn-log-export-csv').disabled = true;
      $('btn-log-export-json').disabled = true;
      $('hist-loaded-label').textContent = '未加载数据';
      toast('外部 Flash 日志已清空', 'ok');
    } catch (err) {
      toast(`清空失败: ${err.message}`, 'err');
    }
  });

  $('btn-log-export-csv').addEventListener('click', async () => {
    const rows = ['seq,uptime_s,voltage_V,current_A,power_W,temp_C'];
    for (const r of state.histRecords) {
      rows.push(`${r.seq},${r.uptimeS.toFixed(1)},${r.voltageV.toFixed(3)},${r.currentA.toFixed(3)},${r.powerW.toFixed(3)},${r.tempC.toFixed(1)}`);
    }
    const res = await window.ffApi.exportData('ff-history-log.csv', rows.join('\n'), 'csv');
    if (!res.canceled) toast(`CSV 已保存至 ${res.filePath}`, 'ok');
  });

  $('btn-log-export-json').addEventListener('click', async () => {
    const res = await window.ffApi.exportData('ff-history-log.json', JSON.stringify(state.histRecords, null, 2), 'json');
    if (!res.canceled) toast(`JSON 已保存至 ${res.filePath}`, 'ok');
  });

  // ==================== Config & Calibration ====================
  function setCfgDirty(dirty) {
    state.cfgDirty = dirty;
    $('cfg-dirty-flag').hidden = !dirty;
  }

  function applyCfgToForm(cfg, markDirty = false) {
    state.cfg = { ...state.cfg, ...cfg };
    $('cfg-seq-badge').textContent = `SEQ ${cfg.seq ?? 0}`;
    $('cfg-shunt').value = cfg.shunt_uohm;
    $('cfg-vg').value = cfg.v_gain_ppm;
    $('cfg-vo').value = cfg.v_offset_mv;
    $('cfg-ig').value = cfg.i_gain_ppm;
    $('cfg-io').value = cfg.i_offset_ma;
    $('cfg-ovp').value = (cfg.ovp_mv / 1000).toFixed(1);
    $('cfg-ocp').value = (cfg.ocp_ma / 1000).toFixed(1);
    $('cfg-otp').value = (cfg.otp_01c / 10).toFixed(1);
    $('cfg-vpmin').value = (cfg.vp_min_mv / 1000).toFixed(1);
    $('cfg-vpmax').value = (cfg.vp_max_mv / 1000).toFixed(1);
    $('cfg-bl').value = cfg.backlight_pct;
    $('cfg-bl-val').textContent = `${cfg.backlight_pct}%`;
    $('cfg-rot').checked = !!cfg.lcd_rotation;
    $('cfg-inv').checked = !!cfg.lcd_invert;
    $('cfg-bgr').checked = !!cfg.lcd_bgr;
    $('cfg-boot-anim-disable').checked = !!cfg.boot_anim_disable;
    setCfgDirty(markDirty);
  }

  function readCfgFromForm() {
    return {
      seq: state.cfg.seq || 0,
      shunt_uohm: Math.round(Number($('cfg-shunt').value) || 500),
      v_gain_ppm: Math.round(Number($('cfg-vg').value) || 1000000),
      v_offset_mv: Math.round(Number($('cfg-vo').value) || 0),
      i_gain_ppm: Math.round(Number($('cfg-ig').value) || 1000000),
      i_offset_ma: Math.round(Number($('cfg-io').value) || 0),
      ovp_mv: Math.round((Number($('cfg-ovp').value) || 34) * 1000),
      ocp_ma: Math.round((Number($('cfg-ocp').value) || 30) * 1000),
      otp_01c: Math.round((Number($('cfg-otp').value) || 60) * 10),
      vp_min_mv: Math.round((Number($('cfg-vpmin').value) || 10) * 1000),
      vp_max_mv: Math.round((Number($('cfg-vpmax').value) || 29.2) * 1000),
      backlight_pct: Math.round(Number($('cfg-bl').value) || 100),
      lcd_rotation: $('cfg-rot').checked ? 1 : 0,
      lcd_invert: $('cfg-inv').checked ? 1 : 0,
      lcd_bgr: $('cfg-bgr').checked ? 1 : 0,
      boot_anim_disable: $('cfg-boot-anim-disable').checked ? 1 : 0,
    };
  }

  $('cfg-form').addEventListener('input', () => setCfgDirty(true));
  $('cfg-form').addEventListener('change', () => setCfgDirty(true));
  $('cfg-bl').addEventListener('input', (e) => {
    $('cfg-bl-val').textContent = `${e.target.value}%`;
  });

  $('btn-cfg-read').addEventListener('click', async () => {
    try {
      applyCfgToForm(await window.ffApi.getConfig(), false);
      toast('已读取设备配置', 'ok');
    } catch (err) {
      toast(err.message, 'err');
    }
  });

  $('btn-cfg-defaults').addEventListener('click', () => {
    applyCfgToForm({
      seq: state.cfg.seq,
      shunt_uohm: 500, v_gain_ppm: 1000000, v_offset_mv: 0, i_gain_ppm: 1000000, i_offset_ma: 0,
      ovp_mv: 34000, ocp_ma: 30000, otp_01c: 600, vp_min_mv: 10000, vp_max_mv: 29200,
      backlight_pct: 100, lcd_rotation: 0, lcd_invert: 1, lcd_bgr: 0, boot_anim_disable: 0,
    }, true);
    toast('已填入默认值（未写入设备）', 'info');
  });

  $('btn-cfg-save').addEventListener('click', async () => {
    const cfg = readCfgFromForm();
    if (cfg.vp_max_mv <= cfg.vp_min_mv) {
      return toast('VP% 100% 电压必须大于 0% 电压', 'warn');
    }
    try {
      await window.ffApi.setConfig(cfg);
      const reloaded = await window.ffApi.getConfig();
      applyCfgToForm(reloaded, false);
      toast('配置已写入 W25Q80 并生效', 'ok');
    } catch (err) {
      toast(`保存失败: ${err.message}`, 'err');
    }
  });

  // ==================== OTA Firmware Update ====================
  let otaLogCount = 0;
  let otaDataLineEl = null;

  function splitFirmwarePath(fullPath) {
    const str = String(fullPath || '');
    const sepIdx = Math.max(str.lastIndexOf('\\'), str.lastIndexOf('/'));
    if (sepIdx < 0) return { dir: '', tail: '', name: str };
    const name = str.slice(sepIdx + 1);
    const dirWithSep = str.slice(0, sepIdx + 1);
    const dirNoTrail = dirWithSep.slice(0, -1);
    const prevSep = Math.max(dirNoTrail.lastIndexOf('\\'), dirNoTrail.lastIndexOf('/'));
    if (prevSep >= 0) {
      return {
        dir: dirWithSep.slice(0, prevSep + 1),
        tail: dirWithSep.slice(prevSep + 1),
        name,
      };
    }
    return { dir: '', tail: dirWithSep, name };
  }

  function setOtaRunState(mode, hintText) {
    const panel = $('ota-progress-wrap');
    panel.dataset.state = mode;
    if (hintText !== undefined) $('ota-hint').textContent = hintText;
  }

  function resetOtaSteps() {
    for (const el of document.querySelectorAll('.ota-step')) {
      el.className = 'ota-step';
    }
  }

  function clearOtaLog(emptyText = '日志已清空。') {
    otaLogCount = 0;
    otaDataLineEl = null;
    const box = $('ota-log');
    box.replaceChildren();
    const empty = document.createElement('div');
    empty.className = 'ota-log-empty';
    empty.textContent = emptyText;
    box.appendChild(empty);
    $('ota-log-meta').textContent = '0 条';
  }

  function writeOtaLog(level, tag, message, replaceDataLine = false) {
    const box = $('ota-log');
    const empty = box.querySelector('.ota-log-empty');
    if (empty) empty.remove();

    const tsText = new Date().toLocaleTimeString('zh-CN', { hour12: false });

    if (replaceDataLine && otaDataLineEl) {
      otaDataLineEl.querySelector('.ota-log-ts').textContent = tsText;
      otaDataLineEl.querySelector('.ota-log-msg').textContent = message;
      box.scrollTop = box.scrollHeight;
      return;
    }

    const row = document.createElement('div');
    row.className = `ota-log-line ${level}`;

    const ts = document.createElement('span');
    ts.className = 'ota-log-ts';
    ts.textContent = tsText;

    const badge = document.createElement('span');
    badge.className = 'ota-log-tag';
    badge.textContent = `[${tag}]`;

    const msg = document.createElement('span');
    msg.className = 'ota-log-msg';
    msg.textContent = message;

    row.append(ts, badge, msg);
    box.appendChild(row);
    otaLogCount++;
    $('ota-log-meta').textContent = `${otaLogCount} 条`;
    if (replaceDataLine) otaDataLineEl = row;
    else otaDataLineEl = null;
    box.scrollTop = box.scrollHeight;
  }

  function setOtaFileInfo(info) {
    state.otaFile = info;
    if (!info) return;
    const parts = splitFirmwarePath(info.filePath);
    const dzEl = $('ota-dropzone');
    dzEl.dataset.hasFile = 'true';
    dzEl.dataset.invalid = info.validSize ? 'false' : 'true';
    $('ota-file-name').textContent = parts.name;
    $('ota-path-display').title = info.filePath;
    $('ota-path-dir').textContent = parts.dir;
    $('ota-path-tail').textContent = parts.tail;
    $('btn-ota-pick').textContent = '更换文件...';

    const badge = $('ota-file-badge');
    badge.hidden = false;
    badge.className = `ota-file-badge ${info.validSize ? 'ok' : 'err'}`;
    badge.textContent = info.validSize ? '校验通过' : '超出 60 KB';

    const ratio = Math.min(100, (info.size / info.maxSize) * 100);
    $('ota-size').textContent = `${info.size.toLocaleString()} B`;
    $('ota-size').style.color = info.validSize ? 'var(--ok)' : 'var(--err)';
    $('ota-size-sub').textContent = `${(info.size / 1024).toFixed(1)} / ${(info.maxSize / 1024).toFixed(1)} KB (${ratio.toFixed(0)}%)`;
    const capFill = $('ota-cap-fill');
    capFill.style.width = `${ratio.toFixed(1)}%`;
    capFill.className = `ota-cap-fill${!info.validSize ? ' err' : ratio > 90 ? ' warn' : ''}`;

    $('ota-crc').textContent = info.crc32Hex;
    $('ota-chunks').textContent = `${info.chunks} 包`;

    resetOtaSteps();
    $('ota-progress-bar').value = 0;
    $('ota-progress-text').textContent = '0% · 等待开始';
    if (!info.validSize) {
      setOtaRunState('error', `固件超出 60 KB 上限 (${info.size.toLocaleString()} / ${info.maxSize.toLocaleString()} B)`);
    } else if (!state.connected) {
      setOtaRunState('idle', '固件已就绪，请先在顶部连接设备');
    } else {
      setOtaRunState('ready', '固件与设备已就绪，点击「开始升级」执行 OTA');
    }

    clearOtaLog();
    writeOtaLog('info', 'FILE', info.filePath);
    writeOtaLog(
      info.validSize ? 'info' : 'err',
      'SIZE',
      `${info.size.toLocaleString()} / ${info.maxSize.toLocaleString()} B (${info.validSize ? 'OK' : 'EXCEEDS 60 KB LIMIT'})`
    );
    writeOtaLog('info', 'CRC32', info.crc32Hex);
    $('btn-ota-start').disabled = !state.connected || !info.validSize;
  }

  $('btn-ota-pick').addEventListener('click', async () => {
    const info = await window.ffApi.pickFirmwareFile();
    if (info) setOtaFileInfo(info);
  });

  $('btn-ota-log-clear').addEventListener('click', () => clearOtaLog());

  const dz = $('ota-dropzone');
  dz.addEventListener('dragover', (e) => { e.preventDefault(); dz.classList.add('dragover'); });
  dz.addEventListener('dragleave', () => dz.classList.remove('dragover'));
  dz.addEventListener('drop', async (e) => {
    e.preventDefault();
    dz.classList.remove('dragover');
    const file = e.dataTransfer.files[0];
    if (!file) return;
    const filePath = window.ffApi.getPathForFile ? window.ffApi.getPathForFile(file) : file.path;
    if (!filePath) return;
    try {
      setOtaFileInfo(await window.ffApi.inspectFirmwareFile(filePath));
    } catch (err) {
      toast(err.message, 'err');
    }
  });

  $('btn-ota-start').addEventListener('click', async () => {
    if (!state.otaFile || !state.otaFile.validSize) return;
    $('btn-ota-start').disabled = true;
    $('btn-ota-pick').disabled = true;
    resetOtaSteps();
    otaDataLineEl = null;
    $('ota-progress-bar').value = 0;
    $('ota-progress-text').textContent = '0% · 准备中...';
    setOtaRunState('running', '升级进行中，请勿断开 USB 供电');
    try {
      await window.ffApi.startOta(state.otaFile.filePath, $('ota-version').value);
      toast('OTA 提交完成，设备即将重启更新', 'ok');
    } catch (err) {
      const activeStep = document.querySelector('.ota-step.active');
      if (activeStep) activeStep.className = 'ota-step error';
      setOtaRunState('error', `升级失败: ${err.message}`);
      writeOtaLog('err', 'ERR', err.message);
      toast(`OTA 失败: ${err.message}`, 'err');
    } finally {
      $('btn-ota-pick').disabled = false;
      $('btn-ota-start').disabled = !state.connected || !state.otaFile || !state.otaFile.validSize;
    }
  });

  // ==================== Protocol Console ====================
  function appendConsole(line) {
    state.rawLines.push(line);
    if (state.rawLines.length > 300) state.rawLines.shift();
    const box = $('console-log');
    box.textContent = state.rawLines.join('\n');
    box.scrollTop = box.scrollHeight;
  }

  $('btn-console-clear').addEventListener('click', () => {
    state.rawLines = [];
    $('console-log').textContent = '日志已清空。';
  });

  $('btn-manual-send').addEventListener('click', async () => {
    const cmd = Number($('manual-cmd').value);
    const hex = $('manual-hex').value;
    try {
      const res = await window.ffApi.sendManualCmd(cmd, hex);
      appendConsole(`[RSP] status=${res.statusName} data=${res.hex}`);
      toast(`指令回复: ${res.statusName}`, res.status === 0 ? 'ok' : 'warn');
    } catch (err) {
      toast(err.message, 'err');
    }
  });

  // ==================== IPC Event Subscriptions ====================
  window.ffApi.onLive(updateLiveUi);

  window.ffApi.onStatus((s) => {
    setConnectedUi(s.connected, s.portPath);
    if (!s.connected) toast('设备连接已断开', 'warn');
  });

  window.ffApi.onRaw((r) => {
    if ($('chk-hide-stream').checked && r.cmd === 0x82) return;
    const t = new Date(r.ts).toLocaleTimeString('zh-CN', { hour12: false });
    appendConsole(`${t} ${r.dir} [${r.len}B] ${r.hex}`);
  });

  window.ffApi.onLog((l) => {
    appendConsole(`[${l.dir}] ${l.text}`);
  });

  window.ffApi.onLogProgress((p) => {
    $('log-progress-bar').style.width = `${p.pct}%`;
    $('log-progress-text').textContent = `${p.loaded}/${p.total} (${p.pct}%)`;
  });

  window.ffApi.onOtaProgress((p) => {
    $('ota-progress-bar').value = p.pct;
    const speedKbps = (p.speedBps / 1024).toFixed(1);
    const sentStr = p.sent.toLocaleString();
    const totalStr = p.total.toLocaleString();
    $('ota-progress-text').textContent = `${p.pct}% · ${sentStr} / ${totalStr} B · ${speedKbps} KB/s`;

    const order = ['begin', 'data', 'commit', 'done'];
    const idx = order.indexOf(p.stage);
    for (const el of document.querySelectorAll('.ota-step')) {
      const sIdx = order.indexOf(el.dataset.step);
      el.className = 'ota-step' + (sIdx < idx || p.stage === 'done' ? ' done' : sIdx === idx ? ' active' : '');
    }

    if (p.stage === 'done') {
      setOtaRunState('done', 'OTA 提交成功，设备即将重启并由 Bootloader 刷写新固件');
    } else {
      setOtaRunState('running', '升级进行中，请勿断开 USB 供电');
    }

    const isData = p.stage === 'data';
    writeOtaLog(p.stage, p.stage.toUpperCase(), p.message, isData);
  });

  // ==================== App OTA & Firmware Update Detection ====================
  function renderAppUpdateState(u) {
    if (!u) return;
    state.appUpdate = u;
    const box = $('app-update-box');
    const statusEl = $('au-status');
    const progEl = $('au-progress');
    const checkBtn = $('btn-app-check');
    const actBtn = $('btn-app-update-action');

    box.dataset.state = u.state || 'idle';
    $('au-ver').textContent = `上位机 v${u.currentVersion || '--'}`;
    progEl.hidden = u.state !== 'downloading';
    if (u.state === 'downloading') progEl.value = u.progress || 0;

    checkBtn.disabled = u.state === 'checking' || u.state === 'downloading';
    actBtn.hidden = true;
    actBtn.disabled = false;

    if (u.state === 'idle') {
      statusEl.textContent = u.mode === 'dev' ? '开发模式 · 仅检测版本' : '未检查更新';
    } else if (u.state === 'checking') {
      statusEl.textContent = '正在检查更新...';
    } else if (u.state === 'up-to-date') {
      statusEl.textContent = `已是最新 (v${u.version || u.currentVersion})`;
    } else if (u.state === 'available') {
      statusEl.textContent = `发现新版 v${u.version}`;
      actBtn.hidden = false;
      actBtn.textContent = u.mode === 'auto' ? '下载更新' : '前往下载';
    } else if (u.state === 'downloading') {
      statusEl.textContent = `下载中 ${u.progress || 0}%`;
    } else if (u.state === 'downloaded') {
      statusEl.textContent = `v${u.version} 已就绪`;
      actBtn.hidden = false;
      actBtn.textContent = '重启安装';
    } else if (u.state === 'error') {
      statusEl.textContent = u.error || '检查更新失败';
    }
  }

  function renderFwUpdateBanner(result, errorMsg = null) {
    const banner = $('fw-update-banner');
    const badge = $('fwu-badge');
    const desc = $('fwu-desc');
    const dlBtn = $('btn-fw-download');
    const notesBtn = $('btn-fw-notes');
    const navBadge = $('ota-nav-badge');

    if (errorMsg) {
      banner.dataset.state = 'error';
      badge.dataset.tone = 'err';
      badge.textContent = '检测失败';
      desc.textContent = errorMsg;
      dlBtn.hidden = true;
      notesBtn.hidden = true;
      navBadge.hidden = true;
      return;
    }

    if (!result || !result.manifest || !result.evaluation) return;
    state.fwUpdate = result;
    const { manifest, evaluation } = result;
    notesBtn.hidden = !manifest.notesUrl;

    if (evaluation.state === 'update-available') {
      banner.dataset.state = 'update-available';
      badge.dataset.tone = 'accent';
      badge.textContent = `发现 v${evaluation.latestVersion}`;
      desc.textContent = `当前设备 v${evaluation.currentVersion} (BL v${evaluation.blVersion || '?'}) → 最新 v${evaluation.latestVersion} (${manifest.ota.size.toLocaleString()} B · CRC32 ${manifest.ota.crc32})`;
      dlBtn.hidden = false;
      dlBtn.disabled = false;
      navBadge.hidden = false;
    } else if (evaluation.state === 'incompatible') {
      banner.dataset.state = 'incompatible';
      badge.dataset.tone = 'warn';
      badge.textContent = '存在兼容限制';
      desc.textContent = evaluation.reason;
      dlBtn.hidden = true;
      navBadge.hidden = true;
    } else if (evaluation.state === 'up-to-date') {
      banner.dataset.state = 'up-to-date';
      badge.dataset.tone = 'ok';
      badge.textContent = '已是最新';
      desc.textContent = `当前设备固件 v${evaluation.currentVersion} 已是最新发布版本。`;
      dlBtn.hidden = true;
      navBadge.hidden = true;
    } else if (evaluation.state === 'ahead') {
      banner.dataset.state = 'ahead';
      badge.dataset.tone = 'neutral';
      badge.textContent = '本地超前';
      desc.textContent = evaluation.reason;
      dlBtn.hidden = true;
      navBadge.hidden = true;
    } else {
      banner.dataset.state = 'idle';
      badge.dataset.tone = 'neutral';
      badge.textContent = `最新 v${manifest.version}`;
      desc.textContent = `云端最新固件 v${manifest.version} (${manifest.ota.size.toLocaleString()} B)，连接设备后可自动对比，也可直接下载载入。`;
      dlBtn.hidden = false;
      dlBtn.disabled = false;
      navBadge.hidden = true;
    }
  }

  async function checkCloudFirmware({ silent = false } = {}) {
    const checkBtn = $('btn-fw-check');
    checkBtn.disabled = true;
    if (!silent) {
      $('fwu-badge').dataset.tone = 'neutral';
      $('fwu-badge').textContent = '检测中...';
      $('fwu-desc').textContent = '正在拉取 firmware-manifest.json...';
    }
    try {
      const payload = state.deviceInfo
        ? { fwVersion: state.deviceInfo.fwVersion, blVersion: state.deviceInfo.blVersion }
        : null;
      const res = await window.ffApi.checkFirmwareUpdate(payload);
      renderFwUpdateBanner(res);
      if (!silent) {
        if (res.evaluation.state === 'update-available') {
          toast(`发现新固件 v${res.evaluation.latestVersion}`, 'info');
        } else if (res.evaluation.state === 'up-to-date') {
          toast('设备固件已是最新版本', 'ok');
        }
      }
    } catch (err) {
      if (!silent) {
        renderFwUpdateBanner(null, `检查固件更新失败: ${err.message}`);
        toast(`检查固件更新失败: ${err.message}`, 'err');
      }
    } finally {
      checkBtn.disabled = false;
    }
  }

  async function initAppInfo() {
    try {
      const info = await window.ffApi.getAppInfo();
      state.appInfo = info;
      $('brand-ver').textContent = `v${info.version} · DC Meter`;
      if (!$('ota-version').dataset.userEdited) {
        $('ota-version').value = `v${info.version}`;
      }
      renderAppUpdateState(info.updateState);
      const modeNames = {
        auto: '自动原地更新 (electron-updater)',
        external: '外链下载提示 (未签名 macOS / Portable / deb)',
        dev: '开发模式 (仅检查版本)',
      };
      $('upd-mode-info').textContent = `平台: ${info.platform}/${info.arch} · 模式: ${modeNames[info.updateMode] || info.updateMode}`;
    } catch (err) {
      console.warn('initAppInfo failed:', err);
    }
  }

  $('ota-version').addEventListener('input', () => {
    $('ota-version').dataset.userEdited = '1';
  });

  $('btn-app-check').addEventListener('click', async () => {
    try {
      const res = await window.ffApi.checkAppUpdate({ silent: false });
      if (res.state === 'available') {
        toast(`发现上位机新版 v${res.version}`, 'info');
      } else if (res.state === 'up-to-date') {
        toast('上位机已是最新版本', 'ok');
      } else if (res.state === 'error') {
        toast(res.error || '检查更新失败', 'err');
      }
    } catch (err) {
      toast(err.message, 'err');
    }
  });

  $('btn-app-update-action').addEventListener('click', async () => {
    const u = state.appUpdate;
    if (!u) return;
    try {
      if (u.state === 'downloaded') {
        await window.ffApi.installAppUpdate();
      } else if (u.state === 'available') {
        if (u.mode === 'auto') {
          await window.ffApi.downloadAppUpdate();
        } else if (u.downloadUrl || u.releaseUrl) {
          await window.ffApi.openExternalUrl(u.downloadUrl || u.releaseUrl);
        }
      }
    } catch (err) {
      toast(`操作失败: ${err.message}`, 'err');
    }
  });

  const updDialog = $('dialog-update-settings');
  $('btn-update-settings').addEventListener('click', async () => {
    if (state.appInfo && state.appInfo.settings) {
      $('upd-auto-check').checked = state.appInfo.settings.autoCheckUpdates !== false;
      $('upd-base-url').value = state.appInfo.settings.updateBaseUrl || '';
    }
    updDialog.showModal();
  });

  $('btn-upd-cancel').addEventListener('click', () => updDialog.close());

  $('form-update-settings').addEventListener('submit', async (e) => {
    e.preventDefault();
    try {
      const saved = await window.ffApi.saveUpdateSettings({
        autoCheckUpdates: $('upd-auto-check').checked,
        updateBaseUrl: $('upd-base-url').value.trim(),
      });
      if (state.appInfo) state.appInfo.settings = saved;
      updDialog.close();
      toast('更新设置已保存', 'ok');
    } catch (err) {
      toast(`保存失败: ${err.message}`, 'err');
    }
  });

  $('btn-fw-check').addEventListener('click', () => checkCloudFirmware({ silent: false }));

  $('btn-fw-notes').addEventListener('click', async () => {
    const url = state.fwUpdate && state.fwUpdate.manifest && state.fwUpdate.manifest.notesUrl;
    if (!url) return;
    try {
      await window.ffApi.openExternalUrl(url);
    } catch (err) {
      toast(err.message, 'err');
    }
  });

  $('btn-fw-download').addEventListener('click', async () => {
    if (!state.fwUpdate || !state.fwUpdate.manifest) return;
    const dlBtn = $('btn-fw-download');
    const prog = $('fwu-progress');
    dlBtn.disabled = true;
    prog.hidden = false;
    prog.value = 0;
    try {
      const fileInfo = await window.ffApi.downloadFirmwareUpdate(state.fwUpdate.manifest);
      setOtaFileInfo(fileInfo);
      $('ota-version').value = fileInfo.version;
      writeOtaLog('ok', 'SHA256', `${fileInfo.sha256} (Verified)`);
      toast(`已下载并校验固件 ${fileInfo.version}，确认后点击「开始升级」`, 'ok');
    } catch (err) {
      toast(`下载固件失败: ${err.message}`, 'err');
      writeOtaLog('err', 'DL', err.message);
    } finally {
      dlBtn.disabled = false;
      prog.hidden = true;
    }
  });

  window.ffApi.onAppUpdate(renderAppUpdateState);

  window.ffApi.onFwUpdateProgress((p) => {
    const prog = $('fwu-progress');
    prog.hidden = false;
    prog.value = p.pct || 0;
  });

  // Init
  initAppInfo();
  refreshPorts();
})();
