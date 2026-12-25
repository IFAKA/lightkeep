import { FACTS } from '../config';
import { json, pix, toCanvas, type Dist, type Pix } from '../lib/data';
import { h, clamp, fitCanvas, more, fit, reduced } from '../lib/dom';
import { depthBlocks } from '../lib/passes';

/**
 * See far: one real frame from a hilltop (vista_far), wiped between "real blocks only" (every pixel the far view drew is
 * replaced by the haze above it, so the world ends in fog) and the whole frame. Three pins sit on the pixels whose
 * depth pass says 20, 56, 100 and 200 blocks (found in the data, not placed by hand).
 */
const TARGETS = [{ b: 20, x: 0.4 }, { b: 56, x: 0.62 }, { b: 100, x: 0.84 }, { b: 200, x: 0.5 }];
const W = 320, H = 240;

function nearOnly(fin: Pix, kind: Pix): HTMLCanvasElement {
  const o = new Uint8ClampedArray(fin.d);
  for (let x = 0; x < W; x++) {
    let first = -1;
    for (let y = 0; y < H; y++) if (kind.d[(y * W + x) * 4] !== 0) { first = y; break; }
    if (first < 1) continue;
    const top = Math.max(0, first - 6), s = (top * W + x) * 4; // a few rows up: the kind pass is a lattice, so the rows just above may already show land
    for (let y = top; y < H; y++) { const i = (y * W + x) * 4; if (y < first || kind.d[i] === 2) { o[i] = fin.d[s]; o[i + 1] = fin.d[s + 1]; o[i + 2] = fin.d[s + 2]; } }
  }
  return toCanvas({ w: W, h: H, d: o });
}

export default async function init(stage: HTMLElement) {
  const [fin, kind, depth, d] = await Promise.all([pix('vista_far/final.png'), pix('vista_far/kind.png'), pix('vista_far/depth.png'), json<Dist>('distance.json')]);
  if (!fin || !kind || !depth) return false;
  const near = nearOnly(fin, kind), full = toCanvas(fin);
  const [oldPx, newPx] = await Promise.all([pix('compare/far_before.png'), pix('compare/far_after.png')]);
  const then = oldPx && newPx ? { old: toCanvas(oldPx), now: toCanvas(newPx) } : null;

  // pins: the ground pixel (not sky) whose depth is nearest the target, leaning toward a preferred x so the labels do not collide
  const pins = TARGETS.map((t) => {
    let best = -1, score = 1e9;
    for (let y = 70; y < H - 30; y++) for (let x = 12; x < W - 12; x++) {
      const i = y * W + x, b = depthBlocks(depth, i); if (b === null || kind.d[i * 4] === 0) continue;
      const sc = Math.abs(b - t.b) * 4 + Math.abs(x - t.x * W) * 0.05;
      if (sc < score) { score = sc; best = i; }
    }
    if (best < 0) return null;
    const b = depthBlocks(depth, best)!;
    return Math.abs(b - t.b) < 1.6 ? { x: best % W, y: Math.floor(best / W), b: t.b } : null; // the label is the target: the pixel's depth is within 1.6 blocks of it
  }).filter((p): p is { x: number; y: number; b: number } => !!p);

  let split = 0.28, mode: 'near' | 'then' = 'near';
  const cv = h('canvas', { class: 'px', role: 'img', 'aria-label': 'One real frame from a hilltop. Left of the line: only real blocks, the world ends in haze. Right: the far view as drawn, out to 224 blocks.' });
  const div = h('div', { class: 'div', style: 'left:28%' });
  const tagL = h('span', { class: 'tag b', text: 'Without far view' }), tagR = h('span', { class: 'tag a', text: 'With far view' });
  const pinEls = pins.map((p) => h('span', { class: 'pin', style: `left:${((p.x + 0.5) / W) * 100}%;top:${((p.y + 0.5) / H) * 100}%` }, h('b', { text: `${p.b} blocks` }), h('i')));
  const { vis, box } = fit(4 / 3, cv, ...pinEls, div, tagL, tagR);
  box.classList.add('lt-cv', 'far-cv'); box.tabIndex = 0;
  box.setAttribute('aria-label', 'Far view comparison. Left and right arrows move the line.');
  const sl = h('input', { type: 'range', min: 0, max: 1, step: 0.005, value: split, 'aria-label': 'Move the line: without far view, with far view' }) as HTMLInputElement;
  const on = d?.settings.find((s) => s.id === 'far_on_d20'), off = d?.settings.find((s) => s.id === 'far_off_d20');
  const seg = h('div', { class: 'seg', role: 'radiogroup', 'aria-label': 'What to compare' });
  const mb = (k: typeof mode, t: string) => {
    const e = h('button', { class: 'chip', type: 'button', role: 'radio', 'aria-checked': String(k === mode), text: t });
    e.addEventListener('click', () => { mode = k; split = k === 'then' ? 0.5 : 0.28; sl.value = String(split); seg.querySelectorAll('button').forEach((q) => q.setAttribute('aria-checked', String(q === e))); draw(); }); seg.append(e);
  };
  mb('near', 'Far view on and off'); if (then) mb('then', 'Then and now');
  stage.append(vis, h('div', { class: 'ctl-row' }, sl, then ? seg : null),
    more(`Left of the line, every pixel the far view drew is replaced by the haze above it, so you see what the real blocks alone give: ${FACTS.nearBlocks} blocks, then the world ends. Right: the frame as the game drew it.`,
      `The pins read the depth pass of this very frame: each sits on the pixel whose ray went about that many blocks. Real blocks reach ${FACTS.nearBlocks}; the first far map is a grid of ${FACTS.farGrid} x ${FACTS.farGrid} cells of ${FACTS.farCellBlocks} x ${FACTS.farCellBlocks} blocks (784 bytes) out to ${FACTS.farBlocks}, the second the same grid with cells of ${FACTS.far2CellBlocks} x ${FACTS.far2CellBlocks} blocks (784 more) out to ${FACTS.far2Blocks}.`,
      on && off ? `Cost on the Pico 2 model, one still frame: ${off.pico_still_draw_ms.median} ms without the far view, ${on.pico_still_draw_ms.median} ms with the first map. The second map is not in these two times. It is a model, not a board measurement.` : null,
      `Then and now: the same hilltop drawn by the real renderer (the capture path of the other pictures), first with the second map compiled out (LK_FAR2=0), then as shipped, about 20 seconds after arriving so the second map is full. The second map holds heights only: no rock relief and no tree tops of its own.`,
      `Real-block distance tops out at ${FACTS.nearBlocks} blocks: a larger value does not compile (static assert). Fog saves no work: it changes colour, not cost.`));

  const x = cv.getContext('2d')!;
  const draw = () => {
    const cw = cv.width, ch = cv.height; x.imageSmoothingEnabled = false; x.clearRect(0, 0, cw, ch);
    const th = mode === 'then' && then;
    x.drawImage(th ? then.old : near, 0, 0, cw, ch);
    x.save(); x.beginPath(); x.rect(split * cw, 0, cw, ch); x.clip(); x.drawImage(th ? then.now : full, 0, 0, cw, ch); x.restore();
    pinEls.forEach((e, i) => { e.hidden = !!th || (pins[i].b > 22 && (pins[i].x + 0.5) / W < split); });
    tagL.textContent = th ? 'Then' : 'Without far view'; tagR.textContent = th ? 'Now' : 'With far view';
    div.style.left = split * 100 + '%'; tagL.hidden = split < 0.3; tagR.hidden = split > 0.7;
  };
  fitCanvas(cv, draw);
  const at = (e: PointerEvent) => { const r = box.getBoundingClientRect(); return clamp((e.clientX - r.left) / r.width, 0, 1); };
  let down = false;
  const move = (f: number) => { split = f; sl.value = String(f); draw(); };
  box.addEventListener('pointerdown', (e) => { down = true; box.setPointerCapture(e.pointerId); move(at(e)); });
  box.addEventListener('pointermove', (e) => { if (down) move(at(e)); });
  box.addEventListener('pointerup', () => { down = false; });
  box.addEventListener('keydown', (e) => { if (e.key === 'ArrowLeft' || e.key === 'ArrowRight') { move(clamp(split + (e.key === 'ArrowRight' ? 0.04 : -0.04), 0, 1)); e.preventDefault(); } });
  sl.addEventListener('input', () => move(+sl.value));
  draw();
  // once, when it first comes into view: the line sweeps from the right, in steps, so the picture teaches itself
  if (!reduced()) {
    const io = new IntersectionObserver(([e]) => {
      if (!e.isIntersecting) return; io.disconnect();
      let n = 0; move(0.9); const t = setInterval(() => { n++; move(0.9 - (0.9 - 0.28) * (n / 10)); if (n >= 10) clearInterval(t); }, 90);
    }, { threshold: 0.6 });
    io.observe(stage);
  }
  return true;
}
