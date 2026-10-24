import { h, fitCanvas, clamp, more, fit } from '../lib/dom';
import { pal, PIXEL } from '../lib/pal';

/**
 * One ray through blocks, drawn from the side, 20 blocks wide (the reach of the real blocks). It does what render.c walk_body does,
 * in two axes instead of three: for each axis keep the distance to the next block edge, take the nearest, step into that block, look at it.
 * The terrain below is a drawing of the idea, not recorded from the game; the numbers under it are (see the chapter).
 */
const W = 20, H = 10;
const GROUND = [3, 3, 3, 3, 4, 4, 3, 3, 3, 4, 5, 5, 6, 6, 5, 4, 4, 5, 6, 7];
const EYE = { x: 0.5, y: 3 + 1.6 };

interface Step { x: number; y: number; t: number; axis: 'x' | 'y'; solid: boolean; nx: number; ny: number }

function walk(deg: number): { steps: Step[]; end: 'hit' | 'sky' | 'reach' } {
  const a = (deg * Math.PI) / 180, dx = Math.cos(a), dy = Math.sin(a);
  let ix = Math.floor(EYE.x), iy = Math.floor(EYE.y);
  const tdx = dx ? 1 / Math.abs(dx) : Infinity, tdy = dy ? 1 / Math.abs(dy) : Infinity;
  let tmx = dx > 0 ? (ix + 1 - EYE.x) * tdx : Infinity, tmy = dy > 0 ? (iy + 1 - EYE.y) * tdy : dy < 0 ? (EYE.y - iy) * tdy : Infinity;
  const steps: Step[] = [];
  for (;;) {
    const axis = tmx < tmy ? 'x' : 'y', t = Math.min(tmx, tmy);
    if (t > W) return { steps, end: 'reach' };
    if (axis === 'x') { ix++; tmx += tdx; } else { iy += dy > 0 ? 1 : -1; tmy += tdy; }
    if (iy >= H) return { steps, end: 'sky' };
    if (iy < 0 || ix >= W) return { steps, end: 'reach' };
    const solid = iy < GROUND[ix];
    steps.push({ x: ix, y: iy, t, axis, solid, nx: tmx, ny: tmy });
    if (solid) return { steps, end: 'hit' };
  }
}

export default async function init(stage: HTMLElement) {
  let deg = -12, k = 0;
  const cv = h('canvas', { class: 'px raycv', role: 'img', 'aria-label': 'A side view of 20 columns of blocks, with one ray stepping block by block from the eye until it hits ground.' });
  const { vis } = fit(2, cv);
  const aim = h('input', { type: 'range', min: -45, max: 12, step: 1, value: deg, 'aria-label': 'Aim of the ray, degrees' }) as HTMLInputElement;
  const stepSl = h('input', { type: 'range', min: 0, max: 1, step: 1, value: 0, 'aria-label': 'Steps taken' }) as HTMLInputElement;
  const next = h('button', { class: 'chip', type: 'button', text: 'Step' });
  const say = h('p', { class: 'cap', role: 'status', 'aria-live': 'polite' });
  let path = walk(deg);
  stage.classList.add('ray');
  stage.append(vis,
    h('div', { class: 'ctl-row' }, h('span', { class: 'lbl', text: 'Aim' }), aim),
    h('div', { class: 'ctl-row' }, h('span', { class: 'lbl', text: 'Steps' }), stepSl, next),
    h('div', { class: 'capbox' }, say),
    more('A drawing of the idea, not a recording: a flat side view with made-up hills, two axes (the game walks three). The grey numbers are the order the blocks are entered in.',
      'What the game does in the same place: render.c walk_body keeps, per axis, the distance to the next block edge as a whole number (16.16 fixed point, not floating point), compares the three, and steps into the block behind the smallest. It stops at the first solid block, the view distance, or the top of the world.',
      'Why it is cheap: a step is a compare, an add and one byte read. No block is tested twice and no ray looks at a block it does not pass through.'));

  const x = cv.getContext('2d')!;
  const draw = () => {
    const P = pal(), cw = cv.width, ch = cv.height, s = Math.min(cw / W, ch / H), ox = (cw - s * W) / 2, oy = (ch - s * H) / 2;
    const X = (v: number) => ox + v * s, Y = (v: number) => oy + (H - v) * s;
    x.clearRect(0, 0, cw, ch); x.imageSmoothingEnabled = false;
    x.fillStyle = P.stage; x.fillRect(ox, oy, s * W, s * H);
    for (let i = 0; i < W; i++) for (let j = 0; j < GROUND[i]; j++) { x.fillStyle = j === GROUND[i] - 1 ? P.good : P.sel; x.fillRect(X(i) + 1, Y(j + 1) + 1, s - 2, s - 2); }
    const seen = path.steps.slice(0, k);
    const fs = Math.max(10, Math.round(s * 0.34));
    x.font = `${fs}px ${PIXEL}`; x.textAlign = 'center'; x.textBaseline = 'middle';
    seen.forEach((st, i) => {
      const last = i === k - 1;
      x.strokeStyle = st.solid ? P.bad : last ? P.text : P.info; x.lineWidth = last || st.solid ? 3 : 2;
      x.strokeRect(X(st.x) + 2, Y(st.y + 1) + 2, s - 4, s - 4);
      x.fillStyle = st.solid ? P.bad : P.text; x.fillText(String(i + 1), X(st.x + 0.5), Y(st.y + 0.5));
    });
    const a = (deg * Math.PI) / 180, tEnd = k === 0 ? Math.min(1, path.steps[0]?.t ?? 1) : path.steps[k - 1].t; // k=0: a short stub so the aim shows before any step
    const full = k >= path.steps.length ? (path.end === 'hit' ? tEnd : path.end === 'sky' ? Math.min(W, (H - EYE.y) / Math.sin(a)) : W) : tEnd;
    x.strokeStyle = P.title; x.lineWidth = 3; x.beginPath(); x.moveTo(X(EYE.x), Y(EYE.y)); x.lineTo(X(EYE.x + Math.cos(a) * full), Y(EYE.y + Math.sin(a) * full)); x.stroke();
    x.fillStyle = P.text; x.fillRect(X(EYE.x) - 5, Y(EYE.y) - 5, 10, 10);
  };
  const set = () => {
    const n = path.steps.length; k = clamp(k, 0, n);
    stepSl.max = String(n); stepSl.value = String(k);
    const lastStep = k >= n;
    if (k === 0) say.textContent = `The ray leaves the eye. It will cross a block edge going across or going up or down: whichever is nearer comes first.`;
    else {
      const st = path.steps[k - 1];
      const edge = st.axis === 'x' ? 'a side edge (across)' : 'a top or bottom edge (up or down)';
      say.textContent = `Step ${k}: crossed ${edge}, into ${st.solid ? 'solid ground. The ray stops here: this block is what the pixel shows.' : 'empty air. Look at it, then go on.'}`;
    }
    if (lastStep && path.end !== 'hit') say.textContent = `Step ${n} was the last: the ray ${path.end === 'sky' ? 'rose out of the world, so the pixel is sky' : 'ran out of reach with no block, so the far view or the fog takes over'}.`;
    draw();
  };
  aim.addEventListener('input', () => { deg = +aim.value; path = walk(deg); k = 0; set(); });
  stepSl.addEventListener('input', () => { k = +stepSl.value; set(); });
  next.addEventListener('click', () => { k = k >= path.steps.length ? 0 : k + 1; set(); });
  fitCanvas(cv, draw);
  k = Math.min(3, path.steps.length); set();
  return true;
}
