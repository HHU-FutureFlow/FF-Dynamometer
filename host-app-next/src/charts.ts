import type { ChartPoint } from './types';

type ChannelKey = 'u' | 'i' | 'p' | 't';

interface RangeState {
  min: number;
  max: number;
  initialized: boolean;
}

const CHANNEL_META: Record<ChannelKey, { name: string; unit: string; dec: number }> = {
  u: { name: 'U', unit: 'V', dec: 3 },
  i: { name: 'I', unit: 'A', dec: 3 },
  p: { name: 'P', unit: 'W', dec: 2 },
  t: { name: 'T', unit: '°C', dec: 1 },
};

function isDarkMode(): boolean {
  const meta = document.querySelector<HTMLMetaElement>('meta[name="color-scheme"]');
  const content = meta?.content ?? 'light dark';
  if (content === 'dark') return true;
  if (content === 'light') return false;
  return window.matchMedia('(prefers-color-scheme: dark)').matches;
}

function getPalette() {
  if (isDarkMode()) {
    return {
      u: '#f0b24a',
      i: '#34d399',
      p: '#60a5fa',
      t: '#fb7185',
      grid: 'rgba(237, 240, 245, 0.065)',
      tick: 'rgba(237, 240, 245, 0.22)',
      border: 'rgba(255, 255, 255, 0.08)',
      text: '#7f8a9c',
      crosshair: 'rgba(237, 240, 245, 0.42)',
      bg: '#101318',
    };
  }
  return {
    u: '#b46900',
    i: '#0a7c49',
    p: '#1d5fd0',
    t: '#be2f43',
    grid: 'rgba(18, 22, 29, 0.07)',
    tick: 'rgba(18, 22, 29, 0.24)',
    border: 'rgba(18, 22, 29, 0.12)',
    text: '#5c6677',
    crosshair: 'rgba(18, 22, 29, 0.4)',
    bg: '#fafbfd',
  };
}

export class ScopeChart {
  private ctx: CanvasRenderingContext2D;
  private points: ChartPoint[] = [];
  private enabled: Record<ChannelKey, boolean>;
  private maxPoints: number;
  private emptyText: string;
  private smooth = true;
  private interactiveZoom = false;
  private viewStart = 0;
  private viewCount = 0;
  private hoverIdx = -1;
  private rafId = 0;
  private dirty = true;
  private pulsePhase = 0;
  private livePulse = false;
  private dragging = false;
  private dragStartX = 0;
  private dragStartIdx = 0;
  private ranges: Record<ChannelKey, RangeState> = {
    u: { min: 0, max: 1, initialized: false },
    i: { min: 0, max: 1, initialized: false },
    p: { min: 0, max: 1, initialized: false },
    t: { min: 0, max: 1, initialized: false },
  };
  private onCursor?: (pt: ChartPoint | null, count: number) => void;
  private pad = { left: 14, right: 14, top: 24, bottom: 22 };
  private ro: ResizeObserver;

  constructor(
    private canvas: HTMLCanvasElement,
    private tooltipEl: HTMLElement | null,
    opts: {
      enabled?: Partial<Record<ChannelKey, boolean>>;
      maxPoints?: number;
      emptyText?: string;
      smooth?: boolean;
      livePulse?: boolean;
      interactiveZoom?: boolean;
      onCursor?: (pt: ChartPoint | null, count: number) => void;
    } = {},
  ) {
    const ctx = canvas.getContext('2d');
    if (!ctx) throw new Error('2D context unavailable');
    this.ctx = ctx;
    this.enabled = { u: true, i: true, p: true, t: false, ...opts.enabled };
    this.maxPoints = opts.maxPoints ?? 300;
    this.emptyText = opts.emptyText ?? '等待采样数据...';
    this.smooth = opts.smooth ?? true;
    this.livePulse = opts.livePulse ?? false;
    this.interactiveZoom = opts.interactiveZoom ?? false;
    this.onCursor = opts.onCursor;

    this.bindEvents();
    this.ro = new ResizeObserver(() => this.schedule());
    this.ro.observe(canvas.parentElement ?? canvas);
    this.schedule();
  }

  private bindEvents() {
    this.canvas.addEventListener('mousemove', (e) => {
      const rect = this.canvas.getBoundingClientRect();
      const x = e.clientX - rect.left;
      const plotW = rect.width - this.pad.left - this.pad.right;
      const data = this.visibleData();

      if (this.dragging && this.interactiveZoom && this.viewCount > 0 && data.length > 1) {
        const dx = x - this.dragStartX;
        const deltaIdx = Math.round((-dx / Math.max(40, plotW)) * this.viewCount);
        this.viewStart = Math.max(0, Math.min(this.points.length - this.viewCount, this.dragStartIdx + deltaIdx));
        this.schedule();
        return;
      }

      if (data.length < 2 || x < this.pad.left || x > rect.width - this.pad.right) {
        this.hoverIdx = -1;
        if (this.tooltipEl) this.tooltipEl.hidden = true;
        this.onCursor?.(null, data.length);
        this.schedule();
        return;
      }

      const ratio = (x - this.pad.left) / Math.max(1, plotW);
      this.hoverIdx = Math.max(0, Math.min(data.length - 1, Math.round(ratio * (data.length - 1))));
      this.updateTooltip(x, e.clientY - rect.top, rect.width, data[this.hoverIdx]);
      this.onCursor?.(data[this.hoverIdx], data.length);
      this.schedule();
    });

    this.canvas.addEventListener('mouseleave', () => {
      this.dragging = false;
      this.hoverIdx = -1;
      if (this.tooltipEl) this.tooltipEl.hidden = true;
      this.onCursor?.(null, this.visibleData().length);
      this.schedule();
    });

    if (this.interactiveZoom) {
      this.canvas.addEventListener('wheel', (e) => {
        if (this.points.length < 4) return;
        e.preventDefault();
        const curCount = this.viewCount > 0 ? this.viewCount : this.points.length;
        const factor = e.deltaY > 0 ? 1.2 : 0.82;
        const nextCount = Math.max(12, Math.min(this.points.length, Math.round(curCount * factor)));
        const rect = this.canvas.getBoundingClientRect();
        const ratio = Math.max(0, Math.min(1, (e.clientX - rect.left - this.pad.left) / Math.max(1, rect.width - this.pad.left - this.pad.right)));
        const anchor = this.viewStart + Math.round(curCount * ratio);
        this.viewCount = nextCount === this.points.length ? 0 : nextCount;
        if (this.viewCount === 0) {
          this.viewStart = 0;
        } else {
          this.viewStart = Math.max(0, Math.min(this.points.length - this.viewCount, Math.round(anchor - this.viewCount * ratio)));
        }
        this.schedule();
      }, { passive: false });

      this.canvas.addEventListener('mousedown', (e) => {
        if (this.viewCount === 0) return;
        this.dragging = true;
        this.dragStartX = e.clientX - this.canvas.getBoundingClientRect().left;
        this.dragStartIdx = this.viewStart;
      });
      window.addEventListener('mouseup', () => {
        this.dragging = false;
      });
      this.canvas.addEventListener('dblclick', () => {
        this.viewCount = 0;
        this.viewStart = 0;
        this.schedule();
      });
    }
  }

  private updateTooltip(mx: number, my: number, width: number, pt: ChartPoint) {
    if (!this.tooltipEl) return;
    const pal = getPalette();
    const lines = [`<div style="color:${pal.text};margin-bottom:2px">t = ${pt.tLabel}</div>`];
    for (const ch of ['u', 'i', 'p', 't'] as ChannelKey[]) {
      if (!this.enabled[ch]) continue;
      const meta = CHANNEL_META[ch];
      lines.push(
        `<div style="display:flex;justify-content:space-between;gap:14px">` +
          `<span style="color:${pal[ch]}">${meta.name}</span>` +
          `<span>${pt[ch].toFixed(meta.dec)} ${meta.unit}</span></div>`,
      );
    }
    this.tooltipEl.innerHTML = lines.join('');
    this.tooltipEl.hidden = false;
    const tipW = this.tooltipEl.offsetWidth || 130;
    const left = mx + 12 + tipW > width ? Math.max(6, mx - tipW - 12) : mx + 12;
    this.tooltipEl.style.left = `${left}px`;
    this.tooltipEl.style.top = `${Math.max(26, my - 14)}px`;
  }

  setEmptyText(text: string) {
    this.emptyText = text;
    this.schedule();
  }

  setSmooth(on: boolean) {
    this.smooth = on;
    this.schedule();
  }

  setChannel(ch: ChannelKey, on: boolean) {
    this.enabled[ch] = on;
    this.schedule();
  }

  setWindow(maxPoints: number) {
    this.maxPoints = maxPoints | 0;
    this.schedule();
  }

  setData(points: ChartPoint[]) {
    this.points = points;
    this.viewStart = 0;
    this.viewCount = 0;
    this.hoverIdx = -1;
    if (this.tooltipEl) this.tooltipEl.hidden = true;
    for (const k of ['u', 'i', 'p', 't'] as ChannelKey[]) this.ranges[k].initialized = false;
    this.schedule();
  }

  pushPoint(pt: ChartPoint) {
    this.points.push(pt);
    if (this.points.length > 3600) this.points.shift();
    this.schedule();
  }

  clear() {
    this.points = [];
    this.viewStart = 0;
    this.viewCount = 0;
    this.hoverIdx = -1;
    if (this.tooltipEl) this.tooltipEl.hidden = true;
    for (const k of ['u', 'i', 'p', 't'] as ChannelKey[]) this.ranges[k].initialized = false;
    this.onCursor?.(null, 0);
    this.schedule();
  }

  invalidate() {
    this.schedule();
  }

  private visibleData(): ChartPoint[] {
    if (this.interactiveZoom && this.viewCount > 0) {
      return this.points.slice(this.viewStart, this.viewStart + this.viewCount);
    }
    if (this.maxPoints > 0 && this.points.length > this.maxPoints) {
      return this.points.slice(this.points.length - this.maxPoints);
    }
    return this.points;
  }

  private schedule() {
    this.dirty = true;
    if (this.rafId) return;
    this.rafId = requestAnimationFrame(() => this.tick());
  }

  private tick() {
    this.rafId = 0;
    const stillAnimating = this.render();
    if (this.dirty || stillAnimating) {
      this.dirty = false;
      this.rafId = requestAnimationFrame(() => this.tick());
    }
  }

  private drawPath(ctx: CanvasRenderingContext2D, xs: number[], ys: number[]) {
    const n = xs.length;
    ctx.moveTo(xs[0], ys[0]);
    if (!this.smooth || n < 3) {
      for (let i = 1; i < n; i++) ctx.lineTo(xs[i], ys[i]);
      return;
    }
    // Smooth Catmull-Rom to cubic Bezier
    for (let i = 0; i < n - 1; i++) {
      const p0x = xs[Math.max(0, i - 1)];
      const p0y = ys[Math.max(0, i - 1)];
      const p1x = xs[i];
      const p1y = ys[i];
      const p2x = xs[i + 1];
      const p2y = ys[i + 1];
      const p3x = xs[Math.min(n - 1, i + 2)];
      const p3y = ys[Math.min(n - 1, i + 2)];
      const cp1x = p1x + (p2x - p0x) / 6;
      const cp1y = p1y + (p2y - p0y) / 6;
      const cp2x = p2x - (p3x - p1x) / 6;
      const cp2y = p2y - (p3y - p1y) / 6;
      ctx.bezierCurveTo(cp1x, cp1y, cp2x, cp2y, p2x, p2y);
    }
  }

  private render(): boolean {
    const parent = this.canvas.parentElement;
    if (!parent) return false;
    const cssW = Math.max(120, parent.clientWidth);
    const cssH = Math.max(90, parent.clientHeight);
    const dpr = Math.min(window.devicePixelRatio || 1, 2);

    const targetW = Math.round(cssW * dpr);
    const targetH = Math.round(cssH * dpr);
    if (this.canvas.width !== targetW || this.canvas.height !== targetH) {
      this.canvas.width = targetW;
      this.canvas.height = targetH;
    }

    const ctx = this.ctx;
    ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
    ctx.clearRect(0, 0, cssW, cssH);

    const pal = getPalette();
    const plotX = this.pad.left;
    const plotY = this.pad.top;
    const plotW = Math.max(40, cssW - this.pad.left - this.pad.right);
    const plotH = Math.max(40, cssH - this.pad.top - this.pad.bottom);

    // Subtle graticule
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

    // Center ticks
    ctx.strokeStyle = pal.tick;
    ctx.beginPath();
    const midY = Math.round(plotY + plotH / 2) + 0.5;
    const midX = Math.round(plotX + plotW / 2) + 0.5;
    for (let i = 0; i <= hDivs * 5; i++) {
      const x = Math.round(plotX + (plotW * i) / (hDivs * 5)) + 0.5;
      ctx.moveTo(x, midY - 2);
      ctx.lineTo(x, midY + 2);
    }
    for (let i = 0; i <= vDivs * 5; i++) {
      const y = Math.round(plotY + (plotH * i) / (vDivs * 5)) + 0.5;
      ctx.moveTo(midX - 2, y);
      ctx.lineTo(midX + 2, y);
    }
    ctx.stroke();

    ctx.strokeStyle = pal.border;
    ctx.strokeRect(Math.round(plotX) + 0.5, Math.round(plotY) + 0.5, Math.round(plotW), Math.round(plotH));

    const data = this.visibleData();
    if (data.length < 2) {
      ctx.font = '12px "Segoe UI Variable Text", "Segoe UI", "Microsoft YaHei UI", system-ui, sans-serif';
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
      return false;
    }

    const activeChs = (['u', 'i', 'p', 't'] as ChannelKey[]).filter((c) => this.enabled[c]);
    let needsMore = false;
    const statsList: Array<{ ch: ChannelKey; min: number; max: number; span: number; lastX: number; lastY: number }> = [];

    ctx.save();
    ctx.beginPath();
    ctx.rect(plotX, plotY, plotW, plotH);
    ctx.clip();

    const xs = new Array<number>(data.length);
    for (let i = 0; i < data.length; i++) {
      xs[i] = plotX + (i / (data.length - 1)) * plotW;
    }

    for (const ch of activeChs) {
      let tMin = Infinity;
      let tMax = -Infinity;
      for (const pt of data) {
        const v = pt[ch];
        if (v < tMin) tMin = v;
        if (v > tMax) tMax = v;
      }
      if (!Number.isFinite(tMin) || !Number.isFinite(tMax)) continue;
      if (tMax === tMin) {
        tMin -= 1;
        tMax += 1;
      } else {
        const margin = (tMax - tMin) * 0.12;
        tMin -= margin;
        tMax += margin;
      }

      // Exponential spring damping for smooth Y-axis scaling
      const rs = this.ranges[ch];
      if (!rs.initialized) {
        rs.min = tMin;
        rs.max = tMax;
        rs.initialized = true;
      } else {
        const alpha = 0.22;
        rs.min += (tMin - rs.min) * alpha;
        rs.max += (tMax - rs.max) * alpha;
        if (Math.abs(tMin - rs.min) > (tMax - tMin) * 0.004 || Math.abs(tMax - rs.max) > (tMax - tMin) * 0.004) {
          needsMore = true;
        }
      }

      const span = Math.max(1e-6, rs.max - rs.min);
      const ys = new Array<number>(data.length);
      for (let i = 0; i < data.length; i++) {
        ys[i] = plotY + plotH - ((data[i][ch] - rs.min) / span) * plotH;
      }

      const col = pal[ch];
      if (ch === activeChs[activeChs.length - 1]) {
        const grad = ctx.createLinearGradient(0, plotY, 0, plotY + plotH);
        grad.addColorStop(0, `${col}22`);
        grad.addColorStop(1, `${col}00`);
        ctx.beginPath();
        this.drawPath(ctx, xs, ys);
        ctx.lineTo(plotX + plotW, plotY + plotH);
        ctx.lineTo(plotX, plotY + plotH);
        ctx.closePath();
        ctx.fillStyle = grad;
        ctx.fill();
      }

      ctx.strokeStyle = col;
      ctx.lineWidth = 1.9;
      ctx.lineJoin = 'round';
      ctx.lineCap = 'round';
      ctx.beginPath();
      this.drawPath(ctx, xs, ys);
      ctx.stroke();

      statsList.push({
        ch,
        min: tMin,
        max: tMax,
        span,
        lastX: xs[xs.length - 1],
        lastY: ys[ys.length - 1],
      });
    }

    // Subtle live tip pulse
    if (this.livePulse && !window.matchMedia('(prefers-reduced-motion: reduce)').matches) {
      this.pulsePhase = (this.pulsePhase + 0.07) % (Math.PI * 2);
      const pulseR = 4 + Math.sin(this.pulsePhase) * 2;
      for (const s of statsList) {
        ctx.fillStyle = `${pal[s.ch]}35`;
        ctx.beginPath();
        ctx.arc(s.lastX, s.lastY, pulseR + 2, 0, Math.PI * 2);
        ctx.fill();
        ctx.fillStyle = pal[s.ch];
        ctx.beginPath();
        ctx.arc(s.lastX, s.lastY, 2.8, 0, Math.PI * 2);
        ctx.fill();
      }
      needsMore = true;
    }

    // Hover crosshair
    if (this.hoverIdx >= 0 && this.hoverIdx < data.length) {
      const hx = Math.round(xs[this.hoverIdx]) + 0.5;
      ctx.strokeStyle = pal.crosshair;
      ctx.lineWidth = 1;
      ctx.setLineDash([3, 3]);
      ctx.beginPath();
      ctx.moveTo(hx, plotY);
      ctx.lineTo(hx, plotY + plotH);
      ctx.stroke();
      ctx.setLineDash([]);

      for (const s of statsList) {
        const rs = this.ranges[s.ch];
        const hy = plotY + plotH - ((data[this.hoverIdx][s.ch] - rs.min) / s.span) * plotH;
        ctx.fillStyle = pal[s.ch];
        ctx.beginPath();
        ctx.arc(hx, hy, 3.6, 0, Math.PI * 2);
        ctx.fill();
        ctx.strokeStyle = pal.bg;
        ctx.lineWidth = 1.6;
        ctx.stroke();
      }
    }

    ctx.restore();

    // Scale strip above plot
    let lx = plotX;
    ctx.font = '10.5px "Cascadia Mono", Consolas, monospace';
    ctx.textAlign = 'left';
    for (const s of statsList) {
      const m = CHANNEL_META[s.ch];
      const txt = `${m.name}: ${s.min.toFixed(2)} ~ ${s.max.toFixed(2)} ${m.unit}`;
      ctx.fillStyle = pal[s.ch];
      ctx.fillText(txt, lx, plotY - 7);
      lx += ctx.measureText(txt).width + 16;
    }

    // Time labels
    ctx.fillStyle = pal.text;
    ctx.textAlign = 'left';
    ctx.fillText(data[0].tLabel, plotX, cssH - 6);
    ctx.textAlign = 'center';
    ctx.fillText(data[Math.floor(data.length / 2)].tLabel, plotX + plotW / 2, cssH - 6);
    ctx.textAlign = 'right';
    ctx.fillText(data[data.length - 1].tLabel, plotX + plotW, cssH - 6);

    return needsMore;
  }

  destroy() {
    this.ro.disconnect();
    if (this.rafId) cancelAnimationFrame(this.rafId);
  }
}

export class Sparkline {
  private ctx: CanvasRenderingContext2D;
  private values: number[] = [];
  private maxLen = 60;
  private ro: ResizeObserver;

  constructor(private canvas: HTMLCanvasElement, private colorVar: '--u' | '--i' | '--p') {
    const ctx = canvas.getContext('2d');
    if (!ctx) throw new Error('2D context unavailable');
    this.ctx = ctx;
    this.ro = new ResizeObserver(() => this.render());
    this.ro.observe(canvas);
  }

  push(v: number) {
    this.values.push(v);
    if (this.values.length > this.maxLen) this.values.shift();
    this.render();
  }

  clear() {
    this.values = [];
    this.render();
  }

  render() {
    const w = this.canvas.clientWidth;
    const h = this.canvas.clientHeight;
    if (w < 20 || h < 12) return;
    const dpr = Math.min(window.devicePixelRatio || 1, 2);
    if (this.canvas.width !== Math.round(w * dpr) || this.canvas.height !== Math.round(h * dpr)) {
      this.canvas.width = Math.round(w * dpr);
      this.canvas.height = Math.round(h * dpr);
    }
    const ctx = this.ctx;
    ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
    ctx.clearRect(0, 0, w, h);
    if (this.values.length < 2) return;

    const pal = getPalette();
    const color = this.colorVar === '--u' ? pal.u : this.colorVar === '--i' ? pal.i : pal.p;
    let min = Math.min(...this.values);
    let max = Math.max(...this.values);
    if (max === min) { min -= 0.5; max += 0.5; }
    const span = max - min;
    const topPad = 6;
    const botPad = 2;
    const plotH = h - topPad - botPad;

    const grad = ctx.createLinearGradient(0, topPad, 0, h);
    grad.addColorStop(0, `${color}28`);
    grad.addColorStop(1, `${color}00`);

    ctx.beginPath();
    for (let i = 0; i < this.values.length; i++) {
      const x = (i / (this.values.length - 1)) * w;
      const y = topPad + plotH - ((this.values[i] - min) / span) * plotH;
      if (i === 0) ctx.moveTo(x, y);
      else ctx.lineTo(x, y);
    }
    ctx.strokeStyle = `${color}88`;
    ctx.lineWidth = 1.4;
    ctx.stroke();

    ctx.lineTo(w, h);
    ctx.lineTo(0, h);
    ctx.closePath();
    ctx.fillStyle = grad;
    ctx.fill();
  }
}
