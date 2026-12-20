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
    mode: null,
    streamOn: true,
    chartPaused: false,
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
  };

  const $ = (id) => document.getElementById(id);

  // Charts
  const liveChart = new window.ScopeChart($('live-chart'), $('live-tooltip'), {
    enabled: { u: true, i: true, p: true, t: false },
    maxPoints: 300,
  });
  const histChart = new window.ScopeChart($('hist-chart'), $('hist-tooltip'), {
    enabled: { u: true, i: true, p: true, t: false },
    maxPoints: 0,
  });

  function toast(message, type = 'info') {
    const el = document.createElement('div');
    el.className = `toast ${type}`;
    el.textContent = message;
    $('toast-container').appendChild(el);
    setTimeout(() => {
      el.style.opacity = '0';
      el.style.transition = 'opacity 0.25s ease';
      setTimeout(() => el.remove(), 260);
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
    const r = (vMv / absI);
    if (r >= 1000) return `${(r / 1000).toFixed(2)} kΩ`;
    if (r >= 1) return `${r.toFixed(2)} Ω`;
    return `${Math.round(r * 1000)} mΩ`;
  }

  function fmtLcdPower(absW) {
    if (absW >= 1000) return absW.toFixed(1);
    if (absW >= 10) return absW.toFixed(2);
    return absW.toFixed(3);
  }

  // ==================== Navigation & Theme ====================
  const navTabs = Array.from(document.querySelectorAll('.nav-item[role="tab"]'));
  const viewPanels = Array.from(document.querySelectorAll('.view-panel'));

  function switchView(viewName) {
    for (const tab of navTabs) {
      const sel = tab.dataset.view === viewName;
      tab.setAttribute('aria-selected', String(sel));
    }
    for (const panel of viewPanels) {
      panel.hidden = panel.id !== `view-${viewName}`;
    }
    if (viewName === 'live') liveChart.render();
    if (viewName === 'logs') histChart.render();
  }

  for (const tab of navTabs) {
    tab.addEventListener('click', () => switchView(tab.dataset.view));
  }

  $('btn-theme').addEventListener('click', () => {
    const root = document.documentElement;
    const isLight = root.dataset.theme === 'light';
    root.dataset.theme = isLight ? 'dark' : 'light';
    $('theme-icon').textContent = isLight ? '🌙' : '☀️';
    $('theme-label').textContent = isLight ? '深色仪器主题' : '浅色仪器主题';
    liveChart.render();
    histChart.render();
  });

  // ==================== Connection & Device State ====================
  function setConnectedUi(connected, mode) {
    state.connected = connected;
    state.mode = mode;

    $('conn-dot').classList.toggle('online', connected);
    const btnConn = $('btn-connect');
    btnConn.textContent = connected ? '断开连接' : '连接设备';
    btnConn.className = connected ? 'btn btn-ghost' : 'btn btn-primary';
    $('btn-stream').disabled = !connected;
    $('btn-energy-reset').disabled = !connected;
    $('btn-log-info').disabled = !connected;
    $('btn-log-clear').disabled = !connected;
    $('btn-log-download').disabled = !connected;
    $('btn-cfg-read').disabled = !connected;
    $('btn-cfg-save').disabled = !connected;
    $('btn-manual-send').disabled = !connected;
    $('btn-ota-start').disabled = !connected || !state.otaFile || !state.otaFile.validSize;
    $('sim-controls').hidden = !(connected && mode === 'mock');

    const pill = $('global-state-pill');
    if (!connected) {
      pill.textContent = '离线';
      pill.className = 'status-pill';
      $('sb-fw').textContent = '--';
      $('sb-bl').textContent = '--';
      $('sb-flash').textContent = '--';
      $('sb-logs').textContent = '--';
    } else {
      pill.textContent = mode === 'mock' ? '模拟在线' : 'USB 在线';
      pill.className = 'status-pill run';
    }
  }

  async function refreshPorts() {
    try {
      const ports = await window.ffApi.listPorts();
      const sel = $('port-select');
      const prev = sel.value;
      sel.innerHTML = '';
      for (const p of ports) {
        const opt = document.createElement('option');
        opt.value = p.path;
        opt.textContent = p.isSimulator
          ? `★ ${p.friendlyName}`
          : `${p.isLikelyDevice ? '● ' : ''}${p.path} — ${p.friendlyName}`;
        sel.appendChild(opt);
      }
      if (prev && Array.from(sel.options).some((o) => o.value === prev)) {
        sel.value = prev;
      } else {
        const best = ports.find((p) => !p.isSimulator && p.isLikelyDevice) || ports[0];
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
    if (!portPath) return toast('请先选择串口或虚拟演示设备', 'warn');

    try {
      const res = await window.ffApi.connect(portPath, 115200);
      setConnectedUi(true, res.mode);
      resetSessionStats();
      toast(res.mode === 'mock' ? '已连接虚拟演示设备（可立即体验完整功能）' : `已连接 ${res.portPath}`, 'ok');

      // Initial device handshake
      const info = await window.ffApi.getInfo();
      $('sb-fw').textContent = info.fwVersion;
      $('sb-bl').textContent = info.blVersion;
      $('sb-flash').textContent = info.flashOk ? `OK (${info.jedecHex})` : 'ERR';
      $('sb-logs').textContent = String(info.logCount);

      const cfg = await window.ffApi.getConfig();
      applyCfgToForm(cfg);

      const logInfo = await window.ffApi.getLogInfo();
      renderLogInfo(logInfo);

      state.streamOn = true;
      $('btn-stream').textContent = '暂停数据流';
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
      $('btn-stream').textContent = state.streamOn ? '暂停数据流' : '开启数据流';
      toast(state.streamOn ? '已开启 10Hz 实时数据流' : '已暂停设备数据流', 'info');
    } catch (err) {
      toast(err.message, 'err');
    }
  });

  for (const btn of document.querySelectorAll('#sim-controls .chip-btn')) {
    btn.addEventListener('click', async () => {
      for (const b of document.querySelectorAll('#sim-controls .chip-btn')) b.classList.remove('active');
      btn.classList.add('active');
      await window.ffApi.setMockScenario(btn.dataset.scenario);
    });
  }

  // ==================== Live Telemetry ====================
  function resetSessionStats() {
    state.stats = { has: false, vMin: Infinity, vMax: 0, iMax: 0, pMax: 0, pSum: 0, cnt: 0 };
    $('live-u-range').textContent = 'MIN -- / MAX --';
    $('live-i-max').textContent = '0.000 A';
    $('live-p-max').textContent = '0.000 W';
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

    // Hero cards
    $('live-u').textContent = d.voltageV.toFixed(3);
    $('live-u-range').textContent = `MIN ${(state.stats.vMin / 1000).toFixed(2)} / MAX ${(state.stats.vMax / 1000).toFixed(2)}`;
    $('live-vp-bar').style.width = `${vpPct}%`;
    $('live-vp-text').textContent = `VP ${String(vpPct).padStart(3, '0')}%`;

    $('live-i').textContent = d.currentA.toFixed(3);
    $('live-i-dir').textContent = isNull ? 'DIR: NULL' : d.currentMa > 0 ? 'DIR: >>> FWD' : 'DIR: <<< REV';
    $('live-i-max').textContent = `${(state.stats.iMax / 1000).toFixed(3)} A`;
    $('live-ah').textContent = `${d.ah.toFixed(3)} Ah`;

    $('live-p').textContent = fmtLcdPower(d.powerW);
    $('live-p-avg').textContent = `AVG ${pAvgW.toFixed(2)} W`;
    $('live-p-max').textContent = `${(state.stats.pMax / 1000).toFixed(2)} W`;
    $('live-wh').textContent = `${d.wh.toFixed(3)} Wh`;

    // Strip stats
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

    $('flag-ov').className = `flag-chip ${isOv ? 'active-warn' : ''}`;
    $('flag-oc').className = `flag-chip ${isOc ? 'active-warn' : ''}`;
    $('flag-ot').className = `flag-chip ${isOt ? 'active-warn' : ''}`;
    $('flag-rev').className = `flag-chip ${isRev ? 'active-info' : ''}`;
    $('flag-hld').className = `flag-chip ${isHld ? 'active-warn' : ''}`;
    $('flag-rec').className = `flag-chip ${isRec ? 'active-ok' : ''}`;

    const pill = $('global-state-pill');
    if (isErr) { pill.textContent = 'ERR'; pill.className = 'status-pill err'; }
    else if (isOv || isOc || isOt) { pill.textContent = 'CAU'; pill.className = 'status-pill cau'; }
    else if (isHld) { pill.textContent = 'HLD'; pill.className = 'status-pill cau'; }
    else { pill.textContent = state.mode === 'mock' ? '模拟 RUN' : 'RUN'; pill.className = 'status-pill run'; }

    // Hardware LCD Mirror
    $('mirror-page-label').textContent = d.uiPageName;
    $('lcd-u').textContent = d.voltageV.toFixed(3);
    $('lcd-i').textContent = isNull ? 'NULL' : (absI / 1000).toFixed(3);
    $('lcd-p').textContent = isNull ? 'NULL' : fmtLcdPower(absP / 1000);
    $('lcd-t1').textContent = isNull ? '' : d.currentMa > 0 ? '>>>' : '<<<';
    $('lcd-t1').style.color = d.currentMa >= 0 ? '#2ee58a' : '#ff9f2e';
    $('lcd-t2').textContent = (isErr || isOv || isOc || isOt) ? '!' : 'USB';
    $('lcd-t2').style.color = isErr ? '#f87171' : (isOv || isOc || isOt) ? '#facc15' : '#22d3ee';
    $('lcd-t3').textContent = isOc ? 'OC' : isOv ? 'OV' : isOt ? 'OT' : isRec ? 'REC' : 'PAU';
    $('lcd-t3').style.color = (isOc || isOv) ? '#facc15' : isOt ? '#ff9f2e' : isRec ? '#2ee58a' : '#facc15';
    $('lcd-vp-fill').style.width = `${vpPct}%`;
    $('lcd-vp').textContent = `VP > ${String(vpPct).padStart(3, '0')}%`;
    $('lcd-energy').textContent = `${d.ah.toFixed(2)}Ah ${d.wh.toFixed(1)}Wh`;
    $('lcd-temp').textContent = `${Math.round(d.tempC)}°C`;
    $('lcd-state').textContent = isErr ? 'ERR' : isHld ? 'HLD' : (isOv || isOc || isOt) ? 'CAU' : 'RUN';
    $('lcd-state').style.color = isErr ? '#f87171' : (isHld || isOv || isOc || isOt) ? '#facc15' : '#2ee58a';
    $('hw-key1').classList.toggle('pressed', d.key1Down);
    $('hw-key2').classList.toggle('pressed', d.key2Down);

    // Chart update
    if (!state.chartPaused) {
      liveChart.pushPoint({
        tLabel: `${d.uptimeS.toFixed(1)}s`,
        u: d.voltageV,
        i: d.currentA,
        p: d.powerW,
        t: d.tempC,
      });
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

  for (const btn of document.querySelectorAll('.ch-pill')) {
    btn.addEventListener('click', () => {
      btn.classList.toggle('active');
      liveChart.setChannel(btn.dataset.ch, btn.classList.contains('active'));
    });
  }

  $('chart-window').addEventListener('change', (e) => {
    liveChart.setWindow(Number(e.target.value));
  });

  $('btn-chart-pause').addEventListener('click', () => {
    state.chartPaused = !state.chartPaused;
    $('btn-chart-pause').textContent = state.chartPaused ? '继续图表' : '暂停图表';
  });

  $('btn-chart-clear').addEventListener('click', () => liveChart.clear());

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
    $('log-count').textContent = `${info.count.toLocaleString()}`;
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
        <td>${r.uptimeS.toFixed(1)}</td>
        <td>${r.voltageV.toFixed(3)}</td>
        <td>${r.currentA.toFixed(3)}</td>
        <td>${r.powerW.toFixed(2)}</td>
        <td>${r.tempC.toFixed(1)}</td>
      </tr>
    `).join('') + (filtered.length > maxRows
      ? `<tr><td colspan="6" class="empty-cell">已显示前 ${maxRows} 条，共 ${filtered.length} 条（导出可获取全部）</td></tr>`
      : '');
  }

  $('btn-log-info').addEventListener('click', async () => {
    try {
      renderLogInfo(await window.ffApi.getLogInfo());
      toast('已刷新 W25Q80 索引信息', 'ok');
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
      $('hist-loaded-label').textContent = `已加载 ${recs.length} 条记录`;
      histChart.setData(recs.map((r) => ({
        tLabel: `#${r.seq}`,
        u: r.voltageV,
        i: r.currentA,
        p: r.powerW,
        t: r.tempC,
      })));
      renderLogTable();
      toast(`成功读取 ${recs.length} 条历史记录`, 'ok');
    } catch (err) {
      toast(`读取失败: ${err.message}`, 'err');
    } finally {
      $('btn-log-download').disabled = !state.connected;
    }
  });

  $('log-search').addEventListener('input', renderLogTable);

  $('btn-log-clear').addEventListener('click', () => {
    $('dialog-clear-flash').showModal();
  });

  $('dialog-clear-flash').addEventListener('close', async () => {
    if ($('dialog-clear-flash').returnValue !== 'confirm') return;
    try {
      await window.ffApi.clearLogs();
      state.histRecords = [];
      histChart.clear();
      renderLogTable();
      renderLogInfo(await window.ffApi.getLogInfo());
      $('btn-log-export-csv').disabled = true;
      $('btn-log-export-json').disabled = true;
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
  function applyCfgToForm(cfg) {
    state.cfg = { ...state.cfg, ...cfg };
    $('cfg-seq-badge').textContent = `SEQ: ${cfg.seq ?? 0}`;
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
    };
  }

  $('cfg-bl').addEventListener('input', (e) => {
    $('cfg-bl-val').textContent = `${e.target.value}%`;
  });

  $('btn-cfg-read').addEventListener('click', async () => {
    try {
      applyCfgToForm(await window.ffApi.getConfig());
      toast('已读取设备最新配置', 'ok');
    } catch (err) {
      toast(err.message, 'err');
    }
  });

  $('btn-cfg-defaults').addEventListener('click', () => {
    applyCfgToForm({
      seq: state.cfg.seq,
      shunt_uohm: 500, v_gain_ppm: 1000000, v_offset_mv: 0, i_gain_ppm: 1000000, i_offset_ma: 0,
      ovp_mv: 34000, ocp_ma: 30000, otp_01c: 600, vp_min_mv: 10000, vp_max_mv: 29200,
      backlight_pct: 100, lcd_rotation: 0, lcd_invert: 1, lcd_bgr: 0,
    });
    toast('已填入默认参数（点击「写入设备 Flash」保存）', 'info');
  });

  $('btn-cfg-save').addEventListener('click', async () => {
    const cfg = readCfgFromForm();
    if (cfg.vp_max_mv <= cfg.vp_min_mv) {
      return toast('VP% 上限电压必须大于下限电压', 'warn');
    }
    try {
      await window.ffApi.setConfig(cfg);
      const reloaded = await window.ffApi.getConfig();
      applyCfgToForm(reloaded);
      toast('配置已安全写入 W25Q80 并立即生效！', 'ok');
    } catch (err) {
      toast(`保存失败: ${err.message}`, 'err');
    }
  });

  // ==================== OTA Firmware Update ====================
  function setOtaFileInfo(info) {
    state.otaFile = info;
    if (!info) return;
    $('ota-meta').hidden = false;
    $('ota-size').textContent = `${info.size.toLocaleString()} B (${(info.size / 1024).toFixed(1)} KB)`;
    $('ota-size').style.color = info.validSize ? 'var(--i)' : 'var(--red)';
    $('ota-crc').textContent = info.crc32Hex;
    $('ota-chunks').textContent = String(info.chunks);
    $('ota-log').textContent = `已加载: ${info.filePath}\n大小: ${info.size} / ${info.maxSize} B (${info.validSize ? '校验通过' : '超出 60KB 上限!'})\nCRC32: ${info.crc32Hex}\n`;
    $('btn-ota-start').disabled = !state.connected || !info.validSize;
  }

  $('btn-ota-pick').addEventListener('click', async () => {
    const info = await window.ffApi.pickFirmwareFile();
    if (info) setOtaFileInfo(info);
  });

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
    $('ota-progress-wrap').hidden = false;
    $('btn-ota-start').disabled = true;
    for (const el of document.querySelectorAll('.ota-step')) el.className = 'ota-step';
    try {
      await window.ffApi.startOta(state.otaFile.filePath, $('ota-version').value);
      toast('OTA 升级包已提交，设备即将重启更新！', 'ok');
    } catch (err) {
      $('ota-log').textContent += `\n[错误] ${err.message}\n`;
      toast(`OTA 失败: ${err.message}`, 'err');
    } finally {
      $('btn-ota-start').disabled = !state.connected || !state.otaFile || !state.otaFile.validSize;
    }
  });

  // ==================== Protocol Console ====================
  function appendConsole(line) {
    state.rawLines.push(line);
    if (state.rawLines.length > 200) state.rawLines.shift();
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
    setConnectedUi(s.connected, s.mode);
    if (!s.connected) toast('设备连接已断开', 'warn');
  });

  window.ffApi.onRaw((r) => {
    if ($('chk-hide-stream').checked && r.cmd === 0x82) return;
    const t = new Date(r.ts).toLocaleTimeString('zh-CN', { hour12: false });
    appendConsole(`[${t}] ${r.dir} (${r.len}B): ${r.hex}`);
  });

  window.ffApi.onLog((l) => {
    appendConsole(`[${l.dir}] ${l.text}`);
  });

  window.ffApi.onLogProgress((p) => {
    $('log-progress-bar').style.width = `${p.pct}%`;
    $('log-progress-text').textContent = `${p.loaded}/${p.total} (${p.pct}%)`;
  });

  window.ffApi.onOtaProgress((p) => {
    $('ota-progress-bar').style.width = `${p.pct}%`;
    $('ota-progress-text').textContent = `${p.pct}% (${(p.speedBps / 1024).toFixed(1)} KB/s)`;
    const order = ['begin', 'data', 'commit', 'done'];
    const idx = order.indexOf(p.stage);
    for (const el of document.querySelectorAll('.ota-step')) {
      const sIdx = order.indexOf(el.dataset.step);
      el.className = 'ota-step' + (sIdx < idx || p.stage === 'done' ? ' done' : sIdx === idx ? ' active' : '');
    }
    $('ota-log').textContent += `[${p.stage.toUpperCase()}] ${p.message}\n`;
    $('ota-log').scrollTop = $('ota-log').scrollHeight;
  });

  // Init
  refreshPorts();
})();
