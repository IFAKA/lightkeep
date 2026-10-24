import { FACTS, SCENES, SCENE_LABEL } from '../config';
import { meta, pix, toCanvas, type Meta, type Pix } from '../lib/data';
import { h, fitCanvas, fmt, fmtI, loop, reduced, more } from '../lib/dom';

export default async function init(stage: HTMLElement) {
  const ids: string[] = []; for (const s of SCENES) { const m = await meta(s); if (m?.passes.includes('dirty') && m.passes.includes('final')) ids.push(s); }
  if (!ids.length) return false;
  const data = new Map<string, { f: Pix; d: Pix; cov: number; m: Meta }>();
  await Promise.all(ids.map(async (id) => { const [f, d, m] = await Promise.all([pix(`${id}/final.png`), pix(`${id}/dirty.png`), meta(id)]); if (f && d && m) { let n = 0; for (let i = 0; i < d.w * d.h; i++) if (d.d[i * 4] > 128) n++; data.set(id, { f, d, m, cov: n / (d.w * d.h) }); } }));
  const have = ids.filter((i) => data.has(i)); if (!have.length) return false;
  let cur = have[0], mode: 'skin' | 'only' | 'blink' = 'skin', skin = 0.6, blink = false;

  const cv = h('canvas', { class: 'px', style: 'width:100%;aspect-ratio:4/3;border:1px solid var(--line2);background:#000', role: 'img', 'aria-label': 'Final frame with its redrawn rectangles' });
  const modeSeg = h('div', { class: 'seg', role: 'radiogroup', 'aria-label': 'View mode' });
  const mb = (k: typeof mode, t: string) => { const b = h('button', { type: 'button', role: 'radio', 'aria-checked': String(k === mode), text: t }); b.addEventListener('click', () => { mode = k; modeSeg.querySelectorAll('button').forEach((x) => x.setAttribute('aria-checked', String(x === b))); draw(); }); modeSeg.append(b); };
  mb('skin', 'Overlay'); mb('only', 'Only redrawn'); mb('blink', 'Blink');
  const sl = h('input', { type: 'range', min: 0, max: 1, step: 0.01, value: skin, 'aria-label': 'Skin opacity' }) as HTMLInputElement;
  const cards = h('div', { class: 'scenecards', role: 'group', 'aria-label': 'Scene' });
  const stat = h('div', { class: 'sr', role: 'status' });
  const note = h('p', { text: '' });
  const counts: string[] = [];
  const btns = new Map<string, HTMLButtonElement>();
  for (const id of have) {
    const e = data.get(id)!;
    const b = h('button', { type: 'button', 'aria-pressed': String(id === cur) }, h('span', { class: 'pct', text: fmt(e.cov * 100, 0) + '%' }), h('span', { class: 'nm', text: SCENE_LABEL[id] ?? id }));
    b.addEventListener('click', () => { cur = id; upd(); });
    cards.append(b); btns.set(id, b);
    const c = e.m.counts.dirty_frames_of_300; counts.push(`${SCENE_LABEL[id] ?? id}: ${c.none} still, ${c.partial} partial, ${c.whole_view} whole view, of 300 frames.`);
  }
  stage.append(
    h('div', { class: 'dr-grid' },
      h('div', {}, cv, h('div', { class: 'td-top dr-ctl' }, modeSeg, h('label', { class: 'lbl' }, 'Skin ', sl))),
      h('div', {}, h('div', { class: 'lbl', text: 'Pixels redrawn' }), cards, stat)),
    more(`Checked: ${fmtI(FACTS.checkedFrames)} frames, every frame's dirty rectangles are compared with a full render by the game's own check.`,
      'Surprise: in these 300-frame runs a partial redraw never happened. A still view redraws nothing; anything moving in the view redraws all of it. The amber shows the one step where a toast came up in a still view.',
      counts, note));
  const off = document.createElement('canvas'), offM = document.createElement('canvas');
  const x = cv.getContext('2d')!;
  function draw() {
    const e = data.get(cur)!; x.imageSmoothingEnabled = false;
    toCanvas(e.f, off);
    const W = cv.width, H = cv.height; x.clearRect(0, 0, W, H);
    if (mode === 'only' || (mode === 'blink' && blink)) {
      x.globalAlpha = 0.22; x.drawImage(off, 0, 0, W, H); x.globalAlpha = 1;
      const m = e.d, id = new ImageData(m.w, m.h); for (let i = 0; i < m.w * m.h; i++) { const on = m.d[i * 4] > 128; id.data[i * 4] = e.f.d[i * 4]; id.data[i * 4 + 1] = e.f.d[i * 4 + 1]; id.data[i * 4 + 2] = e.f.d[i * 4 + 2]; id.data[i * 4 + 3] = on ? 255 : 0; }
      offM.width = m.w; offM.height = m.h; offM.getContext('2d')!.putImageData(id, 0, 0); x.drawImage(offM, 0, 0, W, H);
    } else {
      x.drawImage(off, 0, 0, W, H);
      const m = e.d, id = new ImageData(m.w, m.h); for (let i = 0; i < m.w * m.h; i++) if (m.d[i * 4] > 128) { id.data[i * 4] = 255; id.data[i * 4 + 1] = 179; id.data[i * 4 + 2] = 71; id.data[i * 4 + 3] = mode === 'blink' ? 0 : 255 * skin; }
      offM.width = m.w; offM.height = m.h; offM.getContext('2d')!.putImageData(id, 0, 0); x.drawImage(offM, 0, 0, W, H);
    }
  }
  function upd() { const e = data.get(cur)!; const n = Math.round(e.cov * e.d.w * e.d.h); note.textContent = e.m.dirty_event ?? ''; stat.textContent = `${fmt(e.cov * 100, 1)}%: ${fmtI(n)} of ${fmtI(e.d.w * e.d.h)} pixels, ${SCENE_LABEL[cur] ?? cur}`; btns.forEach((b, k) => b.setAttribute('aria-pressed', String(k === cur))); draw(); }
  sl.addEventListener('input', () => { skin = +sl.value; draw(); });
  fitCanvas(cv, draw); upd();
  let acc = 0;
  if (!reduced()) loop(cv, (_t, dt) => { if (mode !== 'blink') return; acc += dt; if (acc > 600) { acc = 0; blink = !blink; draw(); } });
  return true;
}
