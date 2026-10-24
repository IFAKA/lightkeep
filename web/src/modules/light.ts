import { SCENES, SCENE_LABEL } from '../config';
import { meta, pix, toCanvas, type Meta, type Pix } from '../lib/data';
import { h, clamp, fitCanvas, more, fit } from '../lib/dom';
import { PASSES } from '../lib/passes';

/**
 * Every pixel, lit: the final frame wiped against the light pass (one level per face, 0 to 32), and a pixel picker that
 * reads that level off as a 32-cell meter. No sun-position sweep exists in the captured data, so there is none here.
 */
const LIGHT = PASSES.find((p) => p.id === 'light')!;
const CELLS = 32;

function colorize(p: Pix): HTMLCanvasElement {
  const o = new ImageData(p.w, p.h);
  for (let i = 0; i < p.w * p.h; i++) {
    const v = p.d[i * 4];
    o.data[i * 4] = LIGHT.tint[0] * v; o.data[i * 4 + 1] = LIGHT.tint[1] * v; o.data[i * 4 + 2] = LIGHT.tint[2] * v; o.data[i * 4 + 3] = 255;
  }
  const c = document.createElement('canvas'); c.width = p.w; c.height = p.h; c.getContext('2d')!.putImageData(o, 0, 0); return c;
}

export default async function init(stage: HTMLElement) {
  const sc: { id: string; m: Meta }[] = [];
  for (const s of SCENES) { const m = await meta(s); if (m?.passes.includes('final') && m.passes.includes('light')) sc.push({ id: s, m }); }
  if (!sc.length) return false;
  let cur = sc[0], fin = document.createElement('canvas'), lit = document.createElement('canvas'), lp: Pix | null = null;
  let split = 0.5, ax = 160, ay = 120;

  const cv = h('canvas', { class: 'px', role: 'img', 'aria-label': 'The final frame, wiped against how much light each face gets' });
  const div = h('div', { class: 'div', style: 'left:50%' });
  const cross = h('div', { class: 'pick' });
  const tagL = h('span', { class: 'tag b', text: 'Light' }), tagR = h('span', { class: 'tag a', text: 'Final' });
  const { vis, box } = fit(4 / 3, cv, div, cross, tagL, tagR);
  box.classList.add('lt-cv'); box.tabIndex = 0;
  box.setAttribute('aria-label', 'Final frame against its light. Left and right arrows move the wipe, shift and arrows pick a pixel.');
  const meter = h('div', { class: 'meter', role: 'img', 'aria-label': 'Light level of the picked pixel' }, ...Array.from({ length: CELLS }, () => h('i')));
  const cells = [...meter.children] as HTMLElement[];
  const lvl = h('span', { class: 'val', role: 'status', 'aria-live': 'polite' });
  const sl = h('input', { type: 'range', min: 0, max: 1, step: 0.005, value: split, 'aria-label': 'Wipe position' }) as HTMLInputElement;
  const sceneSeg = h('div', { class: 'seg', role: 'radiogroup', 'aria-label': 'Scene' });
  stage.append(vis, sceneSeg, h('div', { class: 'ctl-row' }, meter, lvl, sl),
    more(`Light: ${LIGHT.what}.`, 'The renderer keeps one level per face, so the picture cannot split sun, torch and sky. A face in sun shadow keeps 150/256 of its light.',
      'Keys: left and right arrows move the wipe; shift and the arrows pick a pixel.'));

  const x = cv.getContext('2d')!;
  function draw() {
    const W = cv.width, H = cv.height; x.imageSmoothingEnabled = false; x.clearRect(0, 0, W, H);
    x.drawImage(lit, 0, 0, W, H);
    x.save(); x.beginPath(); x.rect(split * W, 0, W, H); x.clip(); x.drawImage(fin, 0, 0, W, H); x.restore();
    div.style.left = split * 100 + '%'; tagL.hidden = split < 0.14; tagR.hidden = split > 0.86;
    cross.style.left = ((ax + 0.5) / 320) * 100 + '%'; cross.style.top = ((ay + 0.5) / 240) * 100 + '%';
    const v = lp ? lp.d[(ay * lp.w + ax) * 4] : 0, n = Math.round((v * CELLS) / 255);
    cells.forEach((c, i) => c.classList.toggle('on', i < n));
    lvl.textContent = `${n} / ${CELLS}`;
  }
  fitCanvas(cv, draw);

  async function load(s: typeof cur) {
    cur = s;
    const [f, l] = await Promise.all([pix(`${s.id}/final.png`), pix(`${s.id}/light.png`)]);
    if (!f || !l) return;
    lp = l; fin = toCanvas(f); lit = colorize(l); draw();
  }
  sceneSeg.append(...sc.map((s) => {
    const b = h('button', { class: 'chip', type: 'button', role: 'radio', 'aria-checked': String(s === cur), text: SCENE_LABEL[s.id] ?? s.id });
    b.addEventListener('click', () => { sceneSeg.querySelectorAll('button').forEach((e) => e.setAttribute('aria-checked', String(e === b))); void load(s); });
    return b;
  }));

  const at = (e: PointerEvent) => {
    const r = box.getBoundingClientRect();
    ax = clamp(Math.floor(((e.clientX - r.left) / r.width) * 320), 0, 319); ay = clamp(Math.floor(((e.clientY - r.top) / r.height) * 240), 0, 239);
    return clamp((e.clientX - r.left) / r.width, 0, 1);
  };
  let down = false;
  box.addEventListener('pointerdown', (e) => { down = true; box.setPointerCapture(e.pointerId); split = at(e); sl.value = String(split); draw(); });
  box.addEventListener('pointermove', (e) => { const f = at(e); if (down) { split = f; sl.value = String(split); } draw(); });
  box.addEventListener('pointerup', () => { down = false; });
  box.addEventListener('keydown', (e) => {
    if (e.shiftKey && e.key.startsWith('Arrow')) { ax = clamp(ax + (e.key === 'ArrowRight' ? 4 : e.key === 'ArrowLeft' ? -4 : 0), 0, 319); ay = clamp(ay + (e.key === 'ArrowDown' ? 4 : e.key === 'ArrowUp' ? -4 : 0), 0, 239); draw(); e.preventDefault(); }
    else if (e.key === 'ArrowLeft' || e.key === 'ArrowRight') { split = clamp(split + (e.key === 'ArrowRight' ? 0.03 : -0.03), 0, 1); sl.value = String(split); draw(); e.preventDefault(); }
  });
  sl.addEventListener('input', () => { split = +sl.value; draw(); });
  await load(cur);
  return true;
}
