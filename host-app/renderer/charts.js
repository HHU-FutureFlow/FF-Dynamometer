'use strict';

/**
 * HiDPI Canvas 2D Multi-Channel Oscilloscope Plotter
 * Explicit theme-aware palette (avoids raw light-dark() strings in Canvas 2D),
 * calibrated graticule with minor axis ticks, subtle trace wash, and crosshair readout.
 */
class ScopeChart {
  constructor(canvas, tooltipEl, options = {}) {
    this.canvas = canvas;
    this.ctx = canvas.getContext('2d');
    this.tooltipEl = tooltipEl;
    this.points = [];
    this.enabled = Object.assign({ u: true, i: true, p: true, t: false }, options.enabled || {});
    this.maxPoints = options.maxPoints || 300;
    this.emptyText = options.emptyText || '等待采样数据...';
    this.onCursor = typeof options.onCursor === 'function' ? options.onCursor : null;
    this.hoverIdx = -1;
    this.pad = { left: 14, right: 14, top: 24, bottom: 22 };

    this.labels = {
      u: { name: 'U', unit: 'V', dec: 3 },
      i: { name: 'I', unit: 'A', dec: 3 },
      p: { name: 'P', unit: 'W', dec: 2 },
      t: { name: 'T', unit: '°C', dec: 1 },
    };

    this._bindEvents();
    this._ro = new ResizeObserver(() => this.render());
    this._ro.observe(canvas.parentElement || canvas);
  }

  _isDark() {
    const meta = document.querySelector('meta[name="color-scheme"]');
    const content = meta ? meta.content : 'light dark';
    if (content === 'dark') return true;
    if (content === 'light') return false;
    return window.matchMedia('(prefers-color-scheme: dark)').matches;
  }

  _palette() {
    if (this._isDark()) {
      return {
        u: '#e6a944',
        i: '#3fc282',
        p: '#5aa4f8',
        t: '#e26d77',
        grid: 'rgba(230, 233, 239, 0.08)',
        tick: 'rgba(230, 233, 239, 0.25)',
        border: '#2c323c',
        text: '#8b95a6',
        crosshair: 'rgba(230, 233, 239, 0.45)',
        bg: '#12151a',
      };
    }
    return {
      u: '#b46900',
      i: '#0f7d47',
      p: '#1c64c7',
      t: '#c0353f',
      grid: 'rgba(21, 25, 32, 0.085)',
      tick: 'rgba(21, 25, 32, 0.25)',
      border: '#d5dbe3',
      text: '#525d6d',
      crosshair: 'rgba(21, 25, 32, 0.42)',
      bg: '#fafbfc',
    };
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
        if (this.onCursor) this.onCursor(null, data.length);
        this.render();
        return;
      }
      const ratio = (x - this.pad.left) / plotW;
      this.hoverIdx = Math.max(0, Math.min(data.length - 1, Math.round(ratio * (data.length - 1))));
      const pt = data[this.hoverIdx];
      this._updateTooltip(e.clientX - rect.left, e.clientY - rect.top, rect.width, pt);
      if (this.onCursor) this.onCursor(pt, data.length);
      this.render();
    });

    this.canvas.addEventListener('mouseleave', () => {
      this.hoverIdx = -1;
      if (this.tooltipEl) this.tooltipEl.hidden = true;
      if (this.onCursor) this.onCursor(null, this._visibleData().length);
      this.render();
    });
  }

  _updateTooltip(mx, my, w, pt) {
    if (!this.tooltipEl || !pt) return;
    const pal = this._palette();
    const lines = [`<div style="color:${pal.text};margin-bottom:2px">t = ${pt.tLabel}</div>`];
    for (const ch of ['u', 'i', 'p', 't']) {
      if (!this.enabled[ch]) continue;
      const meta = this.labels[ch];
      const val = Number(pt[ch] ?? 0).toFixed(meta.dec);
      lines.push(
        `<div style="display:flex;justify-content:space-between;gap:14px">` +
        `<span style="color:${pal[ch]}">${meta.name}</span>` +
        `<span>${val} ${meta.unit}</span></div>`
      );
    }
    this.tooltipEl.innerHTML = lines.join('');
    this.tooltipEl.hidden = false;
    const tipW = this.tooltipEl.offsetWidth || 130;
    const left = mx + 12 + tipW > w ? Math.max(6, mx - tipW - 12) : mx + 12;
    const top = Math.max(26, my - 14);
    this.tooltipEl.style.left = `${left}px`;
    this.tooltipEl.style.top = `${top}px`;
  }

  setEmptyText(text) {
    this.emptyText = text;
    this.render();
  }

  setData(points) {
    this.points = points || [];
    this.hoverIdx = -1;
    if (this.tooltipEl) this.tooltipEl.hidden = true;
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
    if (this.onCursor) this.onCursor(null, 0);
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
    const cssW = Math.max(120, parent.clientWidth);
    const cssH = Math.max(90, parent.clientHeight);
    const dpr = Math.min(window.devicePixelRatio || 1, 2);

    if (this.canvas.width !== Math.round(cssW * dpr) || this.canvas.height !== Math.round(cssH * dpr)) {
      this.canvas.width = Math.round(cssW * dpr);
      this.canvas.height = Math.round(cssH * dpr);
    }

    const ctx = this.ctx;
    ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
    ctx.clearRect(0, 0, cssW, cssH);

    const pal = this._palette();
    const plotX = this.pad.left;
    const plotY = this.pad.top;
    const plotW = Math.max(40, cssW - this.pad.left - this.pad.right);
    const plotH = Math.max(40, cssH - this.pad.top - this.pad.bottom);

    // Major graticule grid (4 vertical divisions, 8 horizontal divisions)
    const vDivs = 4;
    const hDivs = 8;
    ctx.strokeStyle = pal.grid;
    ctx.lineWidth = 1;
    ctx.beginPath();
    for (let g = 1; g < vDivs; g++) {
      const y = Math.round(plotY + (plotH * g) / vDivs) + 0.5;
      ctx.moveTo(plotX, y);
      ctx.lineTo(plotX + plotW, y);
    }
    for (let g = 1; g < hDivs; g++) {
      const x = Math.round(plotX + (plotW * g) / hDivs) + 0.5;
      ctx.moveTo(x, plotY);
      ctx.lineTo(x, plotY + plotH);
    }
    ctx.stroke();

    // Minor center-axis ticks
    ctx.strokeStyle = pal.tick;
    ctx.beginPath();
    const midY = Math.round(plotY + plotH / 2) + 0.5;
    const midX = Math.round(plotX + plotW / 2) + 0.5;
    for (let i = 0; i <= hDivs * 5; i++) {
      const x = Math.round(plotX + (plotW * i) / (hDivs * 5)) + 0.5;
      ctx.moveTo(x, midY - 2.5);
      ctx.lineTo(x, midY + 2.5);
    }
    for (let i = 0; i <= vDivs * 5; i++) {
      const y = Math.round(plotY + (plotH * i) / (vDivs * 5)) + 0.5;
      ctx.moveTo(midX - 2.5, y);
      ctx.lineTo(midX + 2.5, y);
    }
    ctx.stroke();

    // Crisp outer plot border
    ctx.strokeStyle = pal.border;
    ctx.strokeRect(Math.round(plotX) + 0.5, Math.round(plotY) + 0.5, Math.round(plotW), Math.round(plotH));

    const data = this._visibleData();
    if (data.length < 2) {
      ctx.font = '12px "Segoe UI", "Microsoft YaHei UI", system-ui, sans-serif';
      const tw = ctx.measureText(this.emptyText).width;
      const cx = plotX + plotW / 2;
      const cy = plotY + plotH / 2;
      ctx.fillStyle = pal.bg;
      ctx.fillRect(cx - tw / 2 - 12, cy - 12, tw + 24, 24);
      ctx.fillStyle = pal.text;
      ctx.textAlign = 'center';
      ctx.textBaseline = 'middle';
      ctx.fillText(this.emptyText, cx, cy);
      ctx.textBaseline = 'alphabetic';
      return;
    }

    const activeChs = ['u', 'i', 'p', 't'].filter((c) => this.enabled[c]);
    const statsList = [];

    ctx.save();
    ctx.beginPath();
    ctx.rect(plotX, plotY, plotW, plotH);
    ctx.clip();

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
        const margin = (max - min) * 0.1;
        min -= margin;
        max += margin;
      }
      const span = max - min;
      const col = pal[ch];

      // Restrained soft fill under the primary/last active channel for depth
      if (ch === activeChs[activeChs.length - 1]) {
        const grad = ctx.createLinearGradient(0, plotY, 0, plotY + plotH);
        grad.addColorStop(0, `${col}18`);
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

      // Main trace
      ctx.strokeStyle = col;
      ctx.lineWidth = 1.7;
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

    // Crosshair on hover
    if (this.hoverIdx >= 0 && this.hoverIdx < data.length) {
      const hx = Math.round(plotX + (this.hoverIdx / (data.length - 1)) * plotW) + 0.5;
      ctx.strokeStyle = pal.crosshair;
      ctx.lineWidth = 1;
      ctx.setLineDash([3, 3]);
      ctx.beginPath();
      ctx.moveTo(hx, plotY);
      ctx.lineTo(hx, plotY + plotH);
      ctx.stroke();
      ctx.setLineDash([]);

      for (const s of statsList) {
        const val = data[this.hoverIdx][s.ch];
        const hy = plotY + plotH - ((val - s.min) / s.span) * plotH;
        ctx.fillStyle = pal[s.ch];
        ctx.beginPath();
        ctx.arc(hx, hy, 3.2, 0, Math.PI * 2);
        ctx.fill();
        ctx.strokeStyle = pal.bg;
        ctx.lineWidth = 1.5;
        ctx.stroke();
      }
    }

    ctx.restore();

    // Scale readout strip above top plot line
    let lx = plotX;
    ctx.font = '11px "Cascadia Mono", Consolas, monospace';
    ctx.textAlign = 'left';
    for (const s of statsList) {
      const m = this.labels[s.ch];
      const txt = `${m.name}: ${s.min.toFixed(2)} ~ ${s.max.toFixed(2)} ${m.unit}`;
      ctx.fillStyle = pal[s.ch];
      ctx.fillText(txt, lx, plotY - 7);
      lx += ctx.measureText(txt).width + 18;
    }

    // Time axis labels below bottom plot line
    ctx.fillStyle = pal.text;
    ctx.textAlign = 'left';
    ctx.fillText(data[0].tLabel, plotX, cssH - 6);
    ctx.textAlign = 'center';
    ctx.fillText(data[Math.floor(data.length / 2)].tLabel, plotX + plotW / 2, cssH - 6);
    ctx.textAlign = 'right';
    ctx.fillText(data[data.length - 1].tLabel, plotX + plotW, cssH - 6);
  }
}

window.ScopeChart = ScopeChart;
