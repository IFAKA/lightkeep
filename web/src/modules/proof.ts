import { FACTS, NAME } from '../config';
import { json, type Budget } from '../lib/data';
import { h, fitCanvas, fmt, fmtI, clamp, more } from '../lib/dom';
import { pal, PIXEL, fontReady } from '../lib/pal';

interface Node { name: string; value: number; cycles: number; children?: Node[]; color: string }
interface Rect { n: Node; x: number; y: number; w: number; h: number }
const COLORS = () => { const P = pal(); return [P.title, P.info, P.bad, P.good, P.shout, P.muted, P.ghost, P.sel]; };

function squarify(items: Node[], x: number, y: number, w: number, hh: number): Rect[] {
  const out: Rect[] = [], total = items.reduce((a, n) => a + n.value, 0); if (total <= 0) return out;
  const q = [...items].sort((a, b) => b.value - a.value); let rx = x, ry = y, rw = w, rh = hh, rest = total;
  while (q.length) {
    const side = Math.min(rw, rh), row: Node[] = []; let sum = 0, best = Infinity;
    const sc = (rw * rh) / rest, worst = (r: Node[], sv: number) => { const A = sv * sc, mx = Math.max(...r.map((n) => n.value)) * sc, mn = Math.min(...r.map((n) => n.value)) * sc; return Math.max((side * side * mx) / (A * A), (A * A) / (side * side * mn)); };
    while (q.length) { const t = [...row, q[0]], s = sum + q[0].value, wv = worst(t, s); if (row.length && wv > best) break; row.push(q.shift()!); sum = s; best = wv; }
    const frac = sum / rest;
    if (rw >= rh) { const cw = rw * frac; let cy = ry; for (const n of row) { const ch = (n.value / sum) * rh; out.push({ n, x: rx, y: cy, w: cw, h: ch }); cy += ch; } rx += cw; rw -= cw; }
    else { const ch = rh * frac; let cx = rx; for (const n of row) { const cw = (n.value / sum) * rw; out.push({ n, x: cx, y: ry, w: cw, h: ch }); cx += cw; } ry += ch; rh -= ch; }
    rest -= sum;
  }
  return out;
}

export default async function init(stage: HTMLElement) {
  const b = await json<Budget>('budget.json');
  if (!b?.functions?.length) return false;
  const groups = new Map<string, Node[]>();
  b.functions.forEach((f) => { const g = f.group ?? ''; (groups.get(g) ?? groups.set(g, []).get(g)!).push({ name: f.name, value: f.share, cycles: f.cycles, color: '' }); });
  const hasGroups = !(groups.size === 1 && groups.has(''));
  const root: Node = { name: 'the frame', value: 1, cycles: 0, color: '', children: [] };
  if (hasGroups) [...groups].forEach(([g, ch], gi) => { const col = COLORS()[gi % 8]; ch.forEach((c) => (c.color = col)); root.children!.push({ name: g || 'other', value: ch.reduce((a, c) => a + c.value, 0), cycles: ch.reduce((a, c) => a + c.cycles, 0), color: col, children: ch }); });
  else root.children = groups.get('')!.map((c, i) => ({ ...c, color: COLORS()[i % 8] }));
  let path: Node[] = [root], rects: Rect[] = [], sel = 0;

  const cv = h('canvas', { class: 'tmcv', tabindex: 0, role: 'application', 'aria-label': 'Treemap of where the frame goes. Arrow keys move, Enter opens, Escape goes up.', title: 'Click or press Enter to open, Escape to go up' });
  const crumb = h('div', { class: 'crumb' }); const info = h('div', { class: 'val', role: 'status', 'aria-live': 'polite' });
  const total = b.functions.reduce((a, f) => a + f.cycles, 0);
  const limits = ['Timings come from a model of the Pico 2.', 'The game has never run on a real board.', 'Only 160 x 120 rays are traced; the rest is filled in.', 'Fog changes colour, not work: it saves nothing.', 'Light is one level per face: no sun, torch or ambient split.'];
  stage.classList.add('pf');
  stage.append(crumb, h('div', { class: 'vis fill' }, cv), info,
    more(h('div', { class: 'methods' }, h('h3', { text: 'How this is known' }),
      h('ul', {}, h('li', { text: 'Cost is counted in instructions under QEMU and turned into time by a model of the Pico 2 that is known to under-count flash stalls. The game has never run on a board; a real board decides.' }),
        h('li', { text: `Every frame's dirty rectangles are checked against a full render over ${fmtI(FACTS.checkedFrames)} frames. In the 300-frame runs a partial redraw never happened.` }),
        h('li', { text: 'The shadow march costs +3.3% of a frame on average and +9.2% on the worst, on that model.' }),
        h('li', { text: `RAM is held under ${fmtI(FACTS.ramBudget)} B by the build itself: over it, the binary is deleted.` }),
        h('li', { text: `The listed functions total ${fmt(total / 1e6, 1)} M cycles in a drawn frame of the walk scene (self cycles, median over 200 frames).` }),
        h('li', { text: 'The renderer traces a coarse lattice of rays (160 x 120 positions, 2 x 2 pixels each) and fills the cells between. The teardown passes hold what the traced rays found, copied to the nearest pixels. There is no heat pass and no per-sprite depth.' }),
        h('li', { text: 'The numbers on this page come from recordings and captured frames, not a live feed.' }),
        h('li', { text: 'Treemap: area is share of the frame. Click or press Enter to open a group, Escape to go up.' }))),
      h('div', {}, h('h3', { text: 'What we do not claim' }), h('ul', {}, ...limits.map((t) => h('li', { text: t })))),
      h('p', { class: 'small', text: 'Built with Vite, TypeScript, GSAP, Lenis, WebGL. ' + NAME + ' is a working name.' })));

  const x = cv.getContext('2d')!;
  const layout = () => { const n = path[path.length - 1]; const W = cv.width, H = cv.height; rects = squarify(n.children ?? [n], 0, 0, W, H); sel = clamp(sel, 0, Math.max(0, rects.length - 1)); };
  const draw = () => {
    layout(); const P = pal(), W = cv.width, H = cv.height, u = Math.max(1, Math.round(W / 480)), fs = 8 * Math.max(2, Math.round(W / 500)); x.clearRect(0, 0, W, H); x.imageSmoothingEnabled = false;
    rects.forEach((r, i) => {
      x.fillStyle = r.n.color; x.fillRect(r.x + 2 * u, r.y + 2 * u, r.w - 4 * u, r.h - 4 * u);
      if (i !== sel) { x.fillStyle = P.dark; x.globalAlpha = 0.28; x.fillRect(r.x + 2 * u, r.y + 2 * u, r.w - 4 * u, r.h - 4 * u); x.globalAlpha = 1; }
      if (i === sel) { x.strokeStyle = P.text; x.lineWidth = 3 * u; x.strokeRect(r.x + 3.5 * u, r.y + 3.5 * u, r.w - 7 * u, r.h - 7 * u); }
      if (r.w > fs * 6 && r.h > fs * 3.5) { x.fillStyle = P.dark; x.font = `${fs}px ${PIXEL}`; x.textBaseline = 'top'; x.fillText(r.n.name.toUpperCase().slice(0, Math.floor((r.w - 16 * u) / (fs * 0.5))), r.x + 8 * u, r.y + 8 * u); x.fillText(fmt(r.n.value * 100) + '%', r.x + 8 * u, r.y + 8 * u + fs * 1.4); }
    });
    const r = rects[sel]; if (r) info.textContent = `${r.n.name}: ${fmt(r.n.value * 100)}% of the frame · ${fmt(r.n.cycles / 1e6, 2)} M cycles${r.n.children ? ' · opens ' + r.n.children.length + ' parts' : ''}`;
    crumb.replaceChildren(...path.flatMap((n, i) => { const bt = h('button', { class: 'chip', type: 'button', text: n.name }); bt.addEventListener('click', () => { path = path.slice(0, i + 1); sel = 0; draw(); }); return [bt]; }));
  };
  const open = () => { const r = rects[sel]; if (r?.n.children) { path.push(r.n); sel = 0; draw(); } };
  const up = () => { if (path.length > 1) { path.pop(); sel = 0; draw(); } };
  const hit = (e: PointerEvent) => { const r = cv.getBoundingClientRect(), px = ((e.clientX - r.left) / r.width) * cv.width, py = ((e.clientY - r.top) / r.height) * cv.height; return rects.findIndex((q) => px >= q.x && px < q.x + q.w && py >= q.y && py < q.y + q.h); };
  cv.addEventListener('pointermove', (e) => { const i = hit(e); if (i >= 0 && i !== sel) { sel = i; draw(); } });
  cv.addEventListener('click', (e) => { const i = hit(e); if (i >= 0) { sel = i; open(); } });
  cv.addEventListener('keydown', (e) => {
    const n = rects.length; let used = true;
    if (e.key === 'ArrowRight' || e.key === 'ArrowDown') sel = (sel + 1) % n; else if (e.key === 'ArrowLeft' || e.key === 'ArrowUp') sel = (sel - 1 + n) % n; else if (e.key === 'Enter' || e.key === ' ') open(); else if (e.key === 'Escape' || e.key === 'Backspace') up(); else used = false;
    if (used) { e.preventDefault(); draw(); }
  });
  void fontReady(16).then(draw); fitCanvas(cv, draw); draw();
  return true;
}
