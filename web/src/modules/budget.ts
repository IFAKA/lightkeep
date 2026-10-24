import { FACTS } from '../config';
import { json, type Budget } from '../lib/data';
import { h, loop, fmt, fmtI, fitCanvas, clamp } from '../lib/dom';
import { phasesOf, frameTotal } from '../lib/phases';

const REGION_COLORS = ['#ffb347', '#62d2c0', '#ff7a8a', '#a6d86e', '#5aa0f0', '#d9c9a3', '#e8905a', '#8fd3a8', '#e0a23a', '#f2d36b'];

export default async function init(stage: HTMLElement) {
  const b = await json<Budget>('budget.json');
  if (!b || !b.frames?.length) return false;
  const ph = phasesOf(b), N = b.frames.length, LIM = b.budget_ms ?? FACTS.frameMs;
  const totals = b.frames.map((f) => frameTotal(f, ph));
  const over = totals.filter((t) => t > LIM).length;
  let cur = 0, playing = false, acc = 0;

  const ms = h('div', { class: 'bigms', 'aria-hidden': 'true' });
  const status = h('div', { class: 'val', role: 'status', 'aria-live': 'polite' });
  const play = h('button', { class: 'btn', type: 'button', 'aria-pressed': 'false', text: 'Replay at 30 fps' });
  const bar = h('div', { class: 'stack', role: 'img' });
  const segs = ph.map((p) => { const i = h('i'); i.style.background = p.color; bar.append(i); return i; });
  const lim = h('span', { class: 'limit', title: `${LIM} ms`, style: 'left:100%' }); lim.style.left = 'calc(100% - 2px)'; bar.append(lim);
  const legend = h('ul', { class: 'legend' });
  const lv = ph.map((p) => { const v = h('span', { class: 'val' }); legend.append(h('li', {}, h('b', { style: `background:${p.color}` }), p.label + ' ', v)); return v; });
  const slider = h('input', { type: 'range', min: 0, max: N - 1, value: 0, 'aria-label': 'Frame number' }) as HTMLInputElement;
  const cv = h('canvas', { class: 'spark', 'aria-hidden': 'true' });

  stage.append(
    h('div', { class: 'bud-top' }, h('div', {}, h('div', { class: 'lbl', text: 'frame cost, recorded' }), ms), h('div', {}, status, h('div', { class: 'hint', text: `${over} of ${N} recorded frames over ${LIM} ms` }), h('div', { style: 'margin-top:10px' }, play))),
    bar, legend, cv, slider,
    h('p', { class: 'hint' }, 'Drag the graph or use ', h('span', { class: 'kbd', text: '←' }), ' ', h('span', { class: 'kbd', text: '→' }), ' on the slider. Red line: 33.3 ms.'),
  );

  const x = cv.getContext('2d')!;
  const draw = () => {
    const W = cv.width, H = cv.height, dpr = W / cv.getBoundingClientRect().width || 1;
    x.clearRect(0, 0, W, H);
    const maxT = Math.max(LIM * 1.25, ...totals), bw = W / N;
    for (let i = 0; i < N; i++) {
      let y = H;
      ph.forEach((p) => { const v = (b.frames[i][p.key] as number) || 0, hh = (v / maxT) * H; y -= hh; x.fillStyle = p.color; x.globalAlpha = i === cur ? 1 : 0.8; x.fillRect(i * bw, y, Math.max(1, bw - 0.5 * dpr), hh); });
    }
    x.globalAlpha = 1;
    x.fillStyle = '#ff5a4a'; x.fillRect(0, H - (LIM / maxT) * H, W, Math.max(1, dpr));
    x.fillStyle = '#f3ecdf'; x.fillRect(cur * bw - dpr, 0, Math.max(2, bw) + dpr, H); x.globalAlpha = 0.25; x.fillRect(cur * bw - dpr, 0, Math.max(2, bw) + dpr, H); x.globalAlpha = 1;
  };
  const set = (i: number) => {
    cur = clamp(Math.round(i), 0, N - 1); slider.value = String(cur);
    const f = b.frames[cur], t = totals[cur];
    ms.innerHTML = `${fmt(t)}<small>ms</small>`; ms.style.color = t > LIM ? 'var(--red)' : 'var(--ink)';
    status.textContent = `frame ${cur} · ${t > LIM ? 'over budget' : fmt(LIM - t) + ' ms to spare'}` + (typeof f.gov_level === 'number' && f.gov_level > 0 ? ` · governor level ${f.gov_level}` : '');
    ph.forEach((p, k) => { const v = (f[p.key] as number) || 0; segs[k].style.width = Math.min(100, (v / LIM) * 100) + '%'; lv[k].textContent = fmt(v, 2) + ' ms'; });
    draw();
  };
  fitCanvas(cv, draw);
  slider.addEventListener('input', () => set(+slider.value));
  const scrub = (e: PointerEvent) => { const r = cv.getBoundingClientRect(); set(((e.clientX - r.left) / r.width) * N - 0.5); };
  cv.addEventListener('pointerdown', (e) => { cv.setPointerCapture(e.pointerId); scrub(e); cv.onpointermove = scrub; });
  cv.addEventListener('pointerup', () => (cv.onpointermove = null));
  play.addEventListener('click', () => { playing = !playing; play.setAttribute('aria-pressed', String(playing)); play.textContent = playing ? 'Pause' : 'Replay at 30 fps'; });
  loop(stage, (_t, dt) => { if (!playing) return; acc += dt; while (acc >= 33.3) { acc -= 33.3; set((cur + 1) % N); } });
  set(0);

  // ---- memory map ----
  const ram = b.ram;
  if (!ram?.regions?.length) return true;
  const total = ram.total || FACTS.ramBudget, CELL = 2048, COLS = 40, ROWS = Math.ceil(total / CELL / COLS);
  const regs = ram.regions.map((r, i) => ({ ...r, color: /free/i.test(r.name) ? '#b7aa95' : REGION_COLORS[i % REGION_COLORS.length], free: /free/i.test(r.name) }));
  let hot = -1;
  const mc = h('canvas', { class: 'memcv', 'aria-hidden': 'true' });
  mc.style.aspectRatio = `${COLS} / ${ROWS}`;
  const info = h('div', { class: 'val', role: 'status', 'aria-live': 'polite', text: `${fmtI(total)} B total` });
  const list = h('ul', { class: 'memlist' });
  const btns = regs.map((r, i) => {
    const bt = h('button', { type: 'button', 'aria-pressed': 'false' }, h('b', { style: `background:${r.free ? 'transparent;border:1px dashed ' + r.color : r.color}` }), h('span', { text: r.name }), h('span', { text: fmtI(r.bytes) + ' B' }));
    bt.addEventListener('mouseenter', () => focus(i)); bt.addEventListener('focus', () => focus(i)); bt.addEventListener('click', () => focus(i));
    list.append(h('li', {}, bt)); return bt;
  });
  stage.append(h('div', { class: 'mem' },
    h('div', {}, h('div', { class: 'lbl', text: `RAM map · ${fmtI(total)} B · one square = ${CELL / 1024} KB · enforced by the build` }), mc, h('p', { class: 'hint', text: 'Hover the map or the list.' })),
    h('div', {}, info, h('div', { style: 'margin-top:12px' }, list))));
  const owner: number[] = []; // cell -> region
  { let acc2 = 0; regs.forEach((r, i) => { const end = acc2 + r.bytes; for (let c = Math.round(acc2 / CELL); c < Math.round(end / CELL); c++) owner[c] = i; acc2 = end; }); }
  const mx = mc.getContext('2d')!;
  const mdraw = () => {
    const W = mc.width, H = mc.height, cw = W / COLS, ch = H / ROWS, g = Math.max(1, cw * 0.1);
    mx.clearRect(0, 0, W, H);
    for (let c = 0; c < COLS * ROWS; c++) {
      const o = owner[c]; if (o === undefined) continue;
      const r = regs[o], px = (c % COLS) * cw, py = Math.floor(c / COLS) * ch;
      mx.globalAlpha = hot < 0 || hot === o ? 1 : 0.22;
      if (r.free) { mx.strokeStyle = r.color; mx.lineWidth = 1; mx.strokeRect(px + g, py + g, cw - 2 * g, ch - 2 * g); } else { mx.fillStyle = r.color; mx.fillRect(px + g, py + g, cw - 2 * g, ch - 2 * g); }
    }
    mx.globalAlpha = 1;
  };
  function focus(i: number) {
    hot = i; btns.forEach((bt, k) => bt.setAttribute('aria-pressed', String(k === i)));
    const r = regs[i]; info.textContent = `${r.name}: ${fmtI(r.bytes)} B · ${fmt((r.bytes / total) * 100)}% of ${fmtI(total)} B`; mdraw();
  }
  mc.addEventListener('pointermove', (e) => { const r = mc.getBoundingClientRect(); const c = Math.floor(((e.clientY - r.top) / r.height) * ROWS) * COLS + Math.floor(((e.clientX - r.left) / r.width) * COLS); if (owner[c] !== undefined) focus(owner[c]); });
  mc.addEventListener('pointerleave', () => { hot = -1; btns.forEach((bt) => bt.setAttribute('aria-pressed', 'false')); info.textContent = `${fmtI(total)} B total`; mdraw(); });
  fitCanvas(mc, mdraw);
  return true;
}
