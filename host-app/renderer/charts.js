'use strict';

/**
 * High-DPI Canvas 2D Multi-Channel Oscilloscope Chart
 * Supports U (V), I (A), P (W), T (°C) with independent normalized auto-scaling,
 * horizontal grid, area gradient glow, and interactive crosshair tooltip.
 */
class ScopeChart {
  constructor(canvas, tooltipEl, options = {}) {
    this.canvas = canvas;
    this.ctx = canvas.getContext('2d');
    this.tooltipEl = tooltipEl;
    this.points = [];
    this.enabled = Object.assign({ u: true, i: true, p: true, t: false }, options.enabled || {});
    this.maxPoints = options.maxPoints || 300;
    this.hoverIdx = -1;
    this.pad = { left: 16, right: 16, top: 18, bottom: 26 };

    this.colors = {
      u: '#ff9f2e',
      i: '#2ee58a',
      p: '#389bff',
      t: '#fb7185',
    };
    this.labels = {
      u: { name: '电压', unit: 'V', dec: 3 },
      i: { name: '电流', unit: 'A', dec: 3 },
      p: { name: '功率', unit: 'W', dec: 2 },
      t: { name: '温度', unit: '°C', dec: 1 },
    };

    this._bindEvents();
    this._ro = new ResizeObserver(() => this.render());
    this._ro.observe(canvas.parentElement || canvas);
  }

  _bindEvents() {
    this.canvas.addEventListener('mousemove', (e) => {
      const rect = this.canvas.getBoundingClientRect();
      const x = e.clientX - rect.left;
      const plotW = rect.width - this.pad.left - this.pad.right;
      const data = this._visibleData();
      if (data.length < 2 || x < this.pad.left || x > rect.width - this.pad.right) {
        this.hoverIdx = -1;
        if (this.tooltipEl) this.tooltipEl.hidden = true;
        this.render();
        return;
      }
      const ratio = (x - this.pad.left) / plotW;
      this.hoverIdx = Math.max(0, Math.min(data.length - 1, Math.round(ratio * (data.length - 1))));
      this._updateTooltip(e.clientX - rect.left, e.clientY - rect.top, rect.width, data[this.hoverIdx]);
      this.render();
    });

    this.canvas.addEventListener('mouseleave', () => {
      this.hoverIdx = -1;
      if (this.tooltipEl) this.tooltipEl.hidden = true;
      this.render();
    });
  }

  _updateTooltip(mx, my, w, pt) {
    if (!this.tooltipEl || !pt) return;
    const lines = [`<div style="color:#94a3b8;margin-bottom:3px">t = ${pt.tLabel}</div>`];
    for (const ch of ['u', 'i', 'p', 't']) {
      if (!this.enabled[ch]) continue;
      const meta = this.labels[ch];
      const val = Number(pt[ch] ?? 0).toFixed(meta.dec);
      lines.push(
        `<div style="display:flex;justify-content:space-between;gap:14px">` +
        `<span style="color:${this.colors[ch]}">● ${meta.name}</span>` +
        `<strong>${val} ${meta.unit}</strong></div>`
      );
    }
    this.tooltipEl.innerHTML = lines.join('');
    this.tooltipEl.hidden = false;
    const tipW = this.tooltipEl.offsetWidth || 150;
    const left = mx + 14 + tipW > w ? Math.max(8, mx - tipW - 14) : mx + 14;
    const top = Math.max(8, my - 16);
    this.tooltipEl.style.left = `${left}px`;
    this.tooltipEl.style.top = `${top}px`;
  }

  setData(points) {
    this.points = points || [];
    this.render();
  }

  pushPoint(pt) {
    this.points.push(pt);
    if (this.points.length > 3600) {
      this.points.shift();
    }
    this.render();
  }

  clear() {
    this.points = [];
    this.hoverIdx = -1;
    if (this.tooltipEl) this.tooltipEl.hidden = true;
    this.render();
  }

  setChannel(ch, on) {
    this.enabled[ch] = !!on;
    this.render();
  }

  setWindow(maxPoints) {
    this.maxPoints = maxPoints | 0;
    this.render();
  }

  _visibleData() {
    if (this.maxPoints > 0 && this.points.length > this.maxPoints) {
      return this.points.slice(this.points.length - this.maxPoints);
    }
    return this.points;
  }

  render() {
    const parent = this.canvas.parentElement;
    if (!parent) return;
    const cssW = Math.max(100, parent.clientWidth);
    const cssH = Math.max(80, parent.clientHeight);
    const dpr = Math.min(window.devicePixelRatio || 1, 2);

    if (this.canvas.width !== Math.round(cssW * dpr) || this.canvas.height !== Math.round(cssH * dpr)) {
      this.canvas.width = Math.round(cssW * dpr);
      this.canvas.height = Math.round(cssH * dpr);
    }

    const ctx = this.ctx;
    ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
    ctx.clearRect(0, 0, cssW, cssH);

    const isLight = document.documentElement.dataset.theme === 'light';
    const gridCol = isLight ? 'rgba(15, 23, 42, 0.08)' : 'rgba(148, 163, 184, 0.10)';
    const textCol = isLight ? '#475569' : '#64748b';

    const plotX = this.pad.left;
    const plotY = this.pad.top;
    const plotW = cssW - this.pad.left - this.pad.right;
    const plotH = cssH - this.pad.top - this.pad.bottom;

    // Grid lines
    ctx.strokeStyle = gridCol;
    ctx.lineWidth = 1;
    ctx.beginPath();
    for (let g = 0; g <= 4; g++) {
      const y = Math.round(plotY + (plotH * g) / 4) + 0.5;
      ctx.moveTo(plotX, y);
      ctx.lineTo(plotX + plotW, y);
    }
    for (let g = 0; g <= 6; g++) {
      const x = Math.round(plotX + (plotW * g) / 6) + 0.5;
      ctx.moveTo(x, plotY);
      ctx.lineTo(x, plotY + plotH);
    }
    ctx.stroke();

    const data = this._visibleData();
    if (data.length < 2) {
      ctx.fillStyle = textCol;
      ctx.font = '12px "Segoe UI", system-ui, sans-serif';
      ctx.textAlign = 'center';
      ctx.fillText('等待数据采样...', cssW / 2, cssH / 2);
      return;
    }

    // Draw each enabled channel
    const activeChs = ['u', 'i', 'p', 't'].filter((c) => this.enabled[c]);
    const statsList = [];

    for (const ch of activeChs) {
      let min = Infinity;
      let max = -Infinity;
      for (const pt of data) {
        const v = pt[ch];
        if (v < min) min = v;
        if (v > max) max = v;
      }
      if (!Number.isFinite(min) || !Number.isFinite(max)) continue;
      if (max === min) {
        min -= 1;
        max += 1;
      } else {
        const pad = (max - min) * 0.12;
        min -= pad;
        max += pad;
      }
      const span = max - min;
      const col = this.colors[ch];

      // Subtle filled gradient under first active channel (or power)
      if (ch === activeChs[activeChs.length - 1]) {
        const grad = ctx.createLinearGradient(0, plotY, 0, plotY + plotH);
        grad.addColorStop(0, `${col}28`);
        grad.addColorStop(1, `${col}00`);
        ctx.beginPath();
        for (let i = 0; i < data.length; i++) {
          const x = plotX + (i / (data.length - 1)) * plotW;
          const y = plotY + plotH - ((data[i][ch] - min) / span) * plotH;
          if (i === 0) ctx.moveTo(x, y);
          else ctx.lineTo(x, y);
        }
        ctx.lineTo(plotX + plotW, plotY + plotH);
        ctx.lineTo(plotX, plotY + plotH);
        ctx.closePath();
        ctx.fillStyle = grad;
        ctx.fill();
      }

      // Main waveform polyline
      ctx.strokeStyle = col;
      ctx.lineWidth = 2;
      ctx.lineJoin = 'round';
      ctx.beginPath();
      for (let i = 0; i < data.length; i++) {
        const x = plotX + (i / (data.length - 1)) * plotW;
        const y = plotY + plotH - ((data[i][ch] - min) / span) * plotH;
        if (i === 0) ctx.moveTo(x, y);
        else ctx.lineTo(x, y);
      }
      ctx.stroke();

      statsList.push({ ch, min, max, span });
    }

    // Compact legend of auto-scale ranges at top-left
    let lx = plotX + 4;
    ctx.font = '11px "Cascadia Mono", Consolas, monospace';
    ctx.textAlign = 'left';
    for (const s of statsList) {
      const m = this.labels[s.ch];
      const txt = `${m.unit}: ${s.min.toFixed(1)}~${s.max.toFixed(1)}`;
      ctx.fillStyle = this.colors[s.ch];
      ctx.fillText(txt, lx, plotY - 5);
      lx += ctx.measureText(txt).width + 16;
    }

    // Time axis labels
    ctx.fillStyle = textCol;
    ctx.textAlign = 'left';
    ctx.fillText(data[0].tLabel, plotX, cssH - 8);
    ctx.textAlign = 'center';
    ctx.fillText(data[Math.floor(data.length / 2)].tLabel, plotX + plotW / 2, cssH - 8);
    ctx.textAlign = 'right';
    ctx.fillText(data[data.length - 1].tLabel, plotX + plotW, cssH - 8);

    // Hover crosshair
    if (this.hoverIdx >= 0 && this.hoverIdx < data.length) {
      const hx = plotX + (this.hoverIdx / (data.length - 1)) * plotW;
      ctx.strokeStyle = isLight ? 'rgba(15, 23, 42, 0.35)' : 'rgba(226, 232, 240, 0.35)';
      ctx.lineWidth = 1;
      ctx.setLineDash([4, 4]);
      ctx.beginPath();
      ctx.moveTo(hx, plotY);
      ctx.lineTo(hx, plotY + plotH);
      ctx.stroke();
      ctx.setLineDash([]);

      for (const s of statsList) {
        const val = data[this.hoverIdx][s.ch];
        const hy = plotY + plotH - ((val - s.min) / s.span) * plotH;
        ctx.fillStyle = this.colors[s.ch];
        ctx.beginPath();
        ctx.arc(hx, hy, 4, 0, Math.PI * 2);
        ctx.fill();
        ctx.strokeStyle = isLight ? '#fff' : '#080c12';
        ctx.lineWidth = 1.5;
        ctx.stroke();
      }
    }
  }
}

window.ScopeChart = ScopeChart;
