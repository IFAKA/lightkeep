import { FACTS, NAME } from '../config';
import { json, type Budget } from '../lib/data';
import { h, fitCanvas, fmt, fmtI, clamp, more } from '../lib/dom';

interface Node { name: string; value: number; cycles: number; children?: Node[]; color: string }
interface Rect { n: Node; x: number; y: number; w: number; h: number }
const COLORS = ['#ffb347', '#62d2c0', '#ff7a8a', '#a6d86e', '#5aa0f0', '#d9c9a3', '#e8905a', '#8fd3a8'];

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
  if (hasGroups) [...groups].forEach(([g, ch], gi) => { const col = COLORS[gi % COLORS.length]; ch.forEach((c) => (c.color = col)); root.children!.push({ name: g || 'other', value: ch.reduce((a, c) => a + c.value, 0), cycles: ch.reduce((a, c) => a + c.cycles, 0), color: col, children: ch }); });
  else root.children = groups.get('')!.map((c, i) => ({ ...c, color: COLORS[i % COLORS.length] }));
  let path: Node[] = [root], rects: Rect[] = [], sel = 0;

  const cv = h('canvas', { class: 'tmcv', tabindex: 0, role: 'application', 'aria-label': 'Treemap of where the frame goes. Arrow keys move, Enter opens, Escape goes up.', title: 'Click or press Enter to open, Escape to go up' });
  const crumb = h('div', { class: 'crumb' }); const info = h('div', { class: 'val', role: 'status', 'aria-live': 'polite' });
  const total = b.functions.reduce((a, f) => a + f.cycles, 0);
  const limits = ['Timings come from a model of the Pico 2.', 'The game has never run on a real board.', 'Only 160 x 120 rays are traced; the rest is filled in.', 'Fog changes colour, not work: it saves nothing.', 'Light is one level per face: no sun, torch or ambient split.'];
  stage.append(h('div', { class: 'pf-grid' },
    h('div', {}, crumb, cv),
    h('div', {}, h('div', { class: 'lbl', text: 'Selected' }), info,
      h('ul', { class: 'limits' }, ...limits.map((t) => h('li', { text: t }))))),
    more(h('div', { class: 'methods' }, h('h3', { text: 'How this is known' }),
      h('ul', {}, h('li', { text: 'Cost is counted in instructions under QEMU and turned into time by a model of the Pico 2 that is known to under-count flash stalls. The game has never run on a board; a real board decides.' }),
        h('li', { text: `Every frame's dirty rectangles are checked against a full render over ${fmtI(FACTS.checkedFrames)} frames. In the 300-frame runs a partial redraw never happened.` }),
        h('li', { text: 'The shadow march costs +3.3% of a frame on average and +9.2% on the worst, on that model.' }),
        h('li', { text: `RAM is held under ${fmtI(FACTS.ramBudget)} B by the build itself: over it, the binary is deleted.` }),
        h('li', { text: `The listed functions total ${fmt(total / 1e6, 1)} M cycles in a drawn frame of the walk scene (self cycles, median over 200 frames).` }),
        h('li', { text: 'The renderer traces a coarse lattice of rays (160 x 120 positions, 2 x 2 pixels each) and fills the cells between. The teardown passes hold what the traced rays found, copied to the nearest pixels. There is no heat pass and no per-sprite depth.' }),
        h('li', { text: 'The numbers on this page come from recordings and captured frames, not a live feed.' }),
        h('li', { text: 'Treemap: area is share of the frame. Click or press Enter to open a group, Escape to go up.' }))),
      h('p', { class: 'small credits', text: 'Built with Vite, TypeScript, GSAP, Lenis, WebGL. Type: Bricolage Grotesque and JetBrains Mono (SIL OFL). No analytics, no cookies, no tracking. ' + NAME + ' is a working name.' })));

  const x = cv.getContext('2d')!;
  const layout = () => { const n = path[path.length - 1]; const W = cv.width, H = cv.height; rects = squarify(n.children ?? [n], 0, 0, W, H); sel = clamp(sel, 0, Math.max(0, rects.length - 1)); };
  const draw = () => {
    layout(); const W = cv.width, H = cv.height, k = W / 900 + 0.4; x.clearRect(0, 0, W, H);
    rects.forEach((r, i) => {
      x.fillStyle = r.n.color; x.globalAlpha = i === sel ? 1 : 0.8; x.fillRect(r.x + 1, r.y + 1, r.w - 2, r.h - 2); x.globalAlpha = 1;
      if (i === sel) { x.strokeStyle = '#f3ecdf'; x.lineWidth = 3; x.strokeRect(r.x + 2, r.y + 2, r.w - 4, r.h - 4); }
      if (r.w > 70 * k && r.h > 34 * k) { x.fillStyle = '#15120f'; x.font = `600 ${Math.round(13 * k + 1)}px JetBrains Mono, monospace`; x.fillText(r.n.name, r.x + 10 * k, r.y + 22 * k); x.font = `${Math.round(12 * k)}px JetBrains Mono, monospace`; x.fillText(fmt(r.n.value * 100) + '%', r.x + 10 * k, r.y + 40 * k); }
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
  fitCanvas(cv, draw); draw();
  return true;
}
