import { pix, toCanvas, type Pix } from '../lib/data';
import { h, clamp, fitCanvas, more, fit, reduced } from '../lib/dom';
import { pal } from '../lib/pal';

/**
 * Sharp where you look: the same captured frame (meadow_day) drawn twice by the real renderer, once with the edge patch off
 * (compare/fovea_before.png, LK_FOVEA_PATCH=0) and once as shipped (compare/fovea_after.png). A line wipes between them.
 * The dashed ellipse is the outer band: past LK_FOVEA_R = 30 percent of the half-diagonal squared, so semi-axes of
 * sqrt(0.30) of the half width and the half height. "Changed pixels" shows where the two frames differ.
 */
const W = 320, H = 240, K = Math.sqrt(0.3);

function changed(a: Pix, b: Pix): { cv: HTMLCanvasElement; n: number } {
  const o = new Uint8ClampedArray(a.d.length); let n = 0;
  for (let i = 0; i < W * H; i++) {
    const j = i * 4, d = Math.abs(a.d[j] - b.d[j]) + Math.abs(a.d[j + 1] - b.d[j + 1]) + Math.abs(a.d[j + 2] - b.d[j + 2]);
    if (d > 24) { o[j] = 255; o[j + 1] = 212; o[j + 2] = 0; o[j + 3] = 255; n++; } else { o[j] = b.d[j] >> 2; o[j + 1] = b.d[j + 1] >> 2; o[j + 2] = b.d[j + 2] >> 2; o[j + 3] = 255; }
  }
  return { cv: toCanvas({ w: W, h: H, d: o }), n };
}

export default async function init(stage: HTMLElement) {
  const [a, b] = await Promise.all([pix('compare/fovea_before.png'), pix('compare/fovea_after.png')]);
  if (!a || !b) return false;
  const full = toCanvas(a), fov = toCanvas(b), diff = changed(a, b);
  let split = 0.34, mode: 'wipe' | 'diff' = 'wipe';

  const cv = h('canvas', { class: 'px', role: 'img', 'aria-label': 'One real frame drawn twice. Left of the line: full quality. Right: the outer band filled from its corners. A dashed ellipse marks the outer band.' });
  const div = h('div', { class: 'div', style: 'left:34%' });
  const tagL = h('span', { class: 'tag b', text: 'Full quality' }), tagR = h('span', { class: 'tag a', text: 'Foveated' });
  const { vis, box } = fit(4 / 3, cv, div, tagL, tagR);
  box.classList.add('lt-cv', 'far-cv'); box.tabIndex = 0;
  box.setAttribute('aria-label', 'Foveation comparison. Left and right arrows move the line.');
  const sl = h('input', { type: 'range', min: 0, max: 1, step: 0.005, value: split, 'aria-label': 'Move the line: full quality, foveated' }) as HTMLInputElement;
  const seg = h('div', { class: 'seg', role: 'radiogroup', 'aria-label': 'View' });
  const mb = (k: typeof mode, t: string) => {
    const e = h('button', { class: 'chip', type: 'button', role: 'radio', 'aria-checked': String(k === mode), text: t });
    e.addEventListener('click', () => { mode = k; seg.querySelectorAll('button').forEach((x) => x.setAttribute('aria-checked', String(x === e))); draw(); }); seg.append(e);
  };
  mb('wipe', 'Wipe'); mb('diff', 'Changed pixels');
  const stat = h('p', { class: 'small', role: 'status' });
  stage.append(vis, h('div', { class: 'ctl-row' }, sl, seg), stat,
    more('Both frames are the same scene, drawn by the real renderer on the Mac: the left with the edge patch compiled out (LK_FOVEA_PATCH=0), the right as the game ships. The centre is the same in both.',
      `The dashed ellipse is the outer band: cells past 30 percent of the half-diagonal squared (LK_FOVEA_R 30). In it, a 4 x 4 cell is filled from its four corner rays when their depths are alike. Water and swaying plants are left out. Changed pixels in this frame: ${diff.n.toLocaleString('en-US')} of ${(W * H).toLocaleString('en-US')} (${((diff.n / (W * H)) * 100).toFixed(1)} percent), a difference in colour of more than a few levels.`));

  const x = cv.getContext('2d')!;
  function draw() {
    const cw = cv.width, ch = cv.height; x.imageSmoothingEnabled = false; x.clearRect(0, 0, cw, ch);
    const wipe = mode === 'wipe';
    x.drawImage(wipe ? full : diff.cv, 0, 0, cw, ch);
    if (wipe) { x.save(); x.beginPath(); x.rect(split * cw, 0, cw, ch); x.clip(); x.drawImage(fov, 0, 0, cw, ch); x.restore(); }
    x.save(); x.strokeStyle = pal().text; x.lineWidth = Math.max(2, Math.round(cw / 160)); x.setLineDash([cw / 40, cw / 60]);
    x.beginPath(); x.ellipse(cw / 2, ch / 2, K * cw / 2, K * ch / 2, 0, 0, Math.PI * 2); x.stroke(); x.restore();
    x.fillStyle = pal().title; const r = Math.max(3, cw / 80); x.fillRect(cw / 2 - r, ch / 2 - 1, r * 2, 2); x.fillRect(cw / 2 - 1, ch / 2 - r, 2, r * 2);
    div.hidden = !wipe; tagL.hidden = !wipe || split < 0.3; tagR.hidden = !wipe || split > 0.7;
    div.style.left = split * 100 + '%';
    stat.textContent = wipe ? 'Dashed line: the outer band. The cross is where you look.' : `Gold: pixels that differ. ${((diff.n / (W * H)) * 100).toFixed(1)} percent of the frame, all in the outer band.`;
  }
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
  void reduced;
  return true;
}
