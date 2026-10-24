import { FACTS, SCENES, SCENE_LABEL } from '../config';
import { meta, pix, toCanvas, type Meta, type Pix } from '../lib/data';
import { h, clamp, fitCanvas, loop, reduced, more } from '../lib/dom';
import { PASSES } from '../lib/passes';

const STEPS: number[] = [...FACTS.sunMarks];
const PARTS = ['light', 'shadow'] as const;

function colorize(id: string, p: Pix): HTMLCanvasElement {
  const d = PASSES.find((x) => x.id === id)!, o = new ImageData(p.w, p.h);
  for (let i = 0; i < p.w * p.h; i++) {
    const v = p.d[i * 4]; let r, g, b;
    if (id === 'shadow') { [r, g, b] = v > 200 ? [255, 90, 74] : v < 40 ? [238, 230, 204] : [51, 46, 41]; }
    else { r = d.tint[0] * v; g = d.tint[1] * v; b = d.tint[2] * v; }
    o.data[i * 4] = r; o.data[i * 4 + 1] = g; o.data[i * 4 + 2] = b; o.data[i * 4 + 3] = 255;
  }
  const c = document.createElement('canvas'); c.width = p.w; c.height = p.h; c.getContext('2d')!.putImageData(o, 0, 0); return c;
}

export default async function init(stage: HTMLElement) {
  const sc: { id: string; m: Meta }[] = []; for (const s of SCENES) { const m = await meta(s); if (m?.passes.includes('final') && PARTS.some((p) => m.passes.includes(p))) sc.push({ id: s, m }); }
  if (!sc.length) return false;
  let cur = sc[0], px = new Map<string, Pix>(), cols = new Map<string, HTMLCanvasElement>(), fin: HTMLCanvasElement = document.createElement('canvas');
  let part = 'light', split = 0.5, steps = 7, px0 = 160, py0 = 120, playing = false, acc = 0;

  // left: wipe between the final frame and one light pass
  const wcv = h('canvas', { role: 'img', 'aria-label': 'Final frame against one light component' });
  const div = h('div', { class: 'div', style: 'left:0' });
  const tagL = h('span', { class: 'tag b' }), tagR = h('span', { class: 'tag a', text: 'Final' });
  const wbox = h('div', { class: 'lt-cv', tabindex: 0, title: 'Drag, or use the arrow keys, to compare', 'aria-label': 'Wipe between the final frame and a light pass. Left and right arrow keys move it.' }, wcv, div, tagL, tagR);
  const sceneSeg = h('div', { class: 'seg', role: 'radiogroup', 'aria-label': 'Scene' });
  const partSeg = h('div', { class: 'seg', role: 'radiogroup', 'aria-label': 'Light component' });
  const sl = h('input', { type: 'range', min: 0, max: 1, step: 0.005, value: split, 'aria-label': 'Wipe position' }) as HTMLInputElement;
  // right: the sun march from a picked pixel
  const mcv = h('canvas', { role: 'img', tabindex: 0, 'aria-label': 'Sun shadow march drawn over the frame. Arrow keys move the start pixel.', title: 'Tap a pixel, or use the arrow keys (shift: 1 px)', style: 'cursor:crosshair' });
  const mbox = h('div', { class: 'lt-cv' }, mcv);
  const stepSl = h('input', { type: 'range', min: 0, max: STEPS.length, step: 1, value: steps, 'aria-label': 'March steps shown' }) as HTMLInputElement;
  const playB = h('button', { class: 'btn', type: 'button', text: 'Play march' });
  const info = h('div', { class: 'val', role: 'status', 'aria-live': 'polite' });
  const lightWhat = PASSES.find((p) => p.id === 'light')!.what, shWhat = PASSES.find((p) => p.id === 'shadow')!.what;
  stage.append(
    h('div', { class: 'lt-row' }, sceneSeg),
    h('div', { class: 'lt-pair' },
      h('div', { class: 'lt-block' }, h('div', { class: 'lt-row' }, partSeg), wbox, h('div', { class: 'lt-help' }, sl)),
      h('div', { class: 'lt-block' }, h('div', { class: 'lt-row' }, h('span', { class: 'lbl', text: 'Sun shadow, seven marks' }), playB), mbox, h('div', { class: 'lt-help' }, h('label', { class: 'lbl' }, 'Steps ', stepSl), info))),
    more(`Light: ${lightWhat}. Sun shadow: ${shWhat}.`,
      `From a lit face the sun march looks toward the sun. The renderer looks at seven marks along the way: four short ones to 4 blocks, then 9.5 and 23. A shadowed face keeps ${FACTS.shadowKeep[0]}/${FACTS.shadowKeep[1]} of its light (${Math.round((FACTS.shadowKeep[0] / FACTS.shadowKeep[1]) * 100)}%).`,
      'The march is a schematic: the seven distances are the renderer\'s own; the direction and spacing on screen are drawn, not projected.',
      'Keys: click or use the arrow keys to pick a pixel (shift: 1 px); the arrow keys also move the wipe.'));

  const partsAvail = () => PARTS.filter((p) => px.has(p));
  const wx = wcv.getContext('2d')!, mx = mcv.getContext('2d')!;
  function drawW() {
    const W = wcv.width, H = wcv.height; wx.imageSmoothingEnabled = false; wx.clearRect(0, 0, W, H);
    const c = cols.get(part); if (!c) return;
    wx.drawImage(c, 0, 0, W, H);
    wx.save(); wx.beginPath(); wx.rect(split * W, 0, W, H); wx.clip(); wx.drawImage(fin, 0, 0, W, H); wx.restore();
    div.style.left = split * 100 + '%'; div.hidden = false;
    const l = PASSES.find((p) => p.id === part)!; tagL.textContent = l.label; tagL.hidden = split < 0.12; tagR.hidden = split > 0.88;
  }
  function drawM() {
    const W = mcv.width, H = mcv.height, k = W / 320; mx.imageSmoothingEnabled = false; mx.clearRect(0, 0, W, H); mx.drawImage(fin, 0, 0, W, H);
    mx.fillStyle = 'rgba(21,18,15,.35)'; mx.fillRect(0, 0, W, H);
    const ang = -0.62, ux = Math.cos(ang), uy = Math.sin(ang), X = (px0 + 0.5) * k, Y = (py0 + 0.5) * k;
    const pos = (b: number) => 26 * k * Math.log2(1 + b / 0.8); // log scale so 0.8 and 23 blocks both fit
    mx.lineWidth = 2 * k; mx.strokeStyle = '#f3ecdf'; mx.setLineDash([5 * k, 4 * k]);
    mx.beginPath(); mx.moveTo(X, Y); mx.lineTo(X + ux * pos(steps ? STEPS[steps - 1] : 0), Y + uy * pos(steps ? STEPS[steps - 1] : 0)); mx.stroke(); mx.setLineDash([]);
    mx.font = `${Math.round(11 * k + 2)}px JetBrains Mono, monospace`;
    STEPS.slice(0, steps).forEach((b, i) => {
      const x = X + ux * pos(b), y = Y + uy * pos(b); mx.fillStyle = i < 5 ? '#ffb347' : '#62d2c0'; mx.strokeStyle = '#15120f'; mx.lineWidth = 2 * k;
      mx.beginPath(); mx.arc(x, y, (i < 5 ? 4 : 6) * k, 0, 7); mx.fill(); mx.stroke();
      mx.fillStyle = '#f3ecdf'; mx.strokeText(String(b), x + 8 * k, y - 6 * k + (i % 2 ? 22 : 0) * k); mx.fillText(String(b), x + 8 * k, y - 6 * k + (i % 2 ? 22 : 0) * k);
    });
    mx.fillStyle = '#fff'; mx.strokeStyle = '#15120f'; mx.beginPath(); mx.rect(X - 5 * k, Y - 5 * k, 10 * k, 10 * k); mx.fill(); mx.stroke();
    // sun glyph at the far end
    const sx = X + ux * pos(23) + 30 * k, sy = Y + uy * pos(23) - 18 * k; if (steps === STEPS.length && sx < W - 12 && sy > 12) { mx.fillStyle = '#ffd08a'; mx.beginPath(); mx.arc(sx, sy, 8 * k, 0, 7); mx.fill(); }
    const s = px.get('shadow'); let st = 'not tested';
    if (s) { const v = s.d[(py0 * 320 + px0) * 4]; st = v > 200 ? 'shadowed' : v < 40 ? 'lit' : 'not tested'; }
    info.textContent = `${steps ? `${STEPS[steps - 1]} blocks` : 'no steps'} · ${st}`;
  }
  const redraw = () => { drawW(); drawM(); };
  fitCanvas(wcv, drawW); fitCanvas(mcv, drawM);

  async function load(s: { id: string; m: Meta }) {
    cur = s; px = new Map(); cols = new Map();
    await Promise.all(['final', ...PARTS].filter((p) => s.m.passes.includes(p)).map(async (p) => { const x = await pix(`${s.id}/${p}.png`); if (x) px.set(p, x); }));
    fin = toCanvas(px.get('final')!); for (const p of PARTS) { const x = px.get(p); if (x) cols.set(p, colorize(p, x)); }
    partSeg.replaceChildren(...partsAvail().map((p) => { const b = h('button', { type: 'button', role: 'radio', 'aria-checked': String(p === part), text: PASSES.find((d) => d.id === p)!.label }); b.addEventListener('click', () => { part = p; partSeg.querySelectorAll('button').forEach((x) => x.setAttribute('aria-checked', String(x === b))); drawW(); }); return b; }));
    if (!partsAvail().includes(part as typeof PARTS[number])) part = partsAvail()[0];
    partSeg.querySelectorAll('button').forEach((x, i) => x.setAttribute('aria-checked', String(partsAvail()[i] === part)));
    mbox.parentElement!.hidden = !px.has('shadow');
    const s2 = px.get('shadow'); if (s2) { let best = -1; for (let i = 0; i < 320 * 240; i++) if (s2.d[i * 4] > 200 && (i % 320) > 50 && (i % 320) < 170 && Math.floor(i / 320) > 150) { best = i; break; } if (best >= 0) { px0 = best % 320; py0 = Math.floor(best / 320); } }
    redraw();
  }
  sceneSeg.append(...sc.map((s) => { const b = h('button', { type: 'button', role: 'radio', 'aria-checked': String(s === cur), text: SCENE_LABEL[s.id] ?? s.id }); b.addEventListener('click', async () => { sceneSeg.querySelectorAll('button').forEach((x) => x.setAttribute('aria-checked', String(x === b))); await load(s); }); return b; }));
  sl.addEventListener('input', () => { split = +sl.value; drawW(); });
  const drag = (e: PointerEvent) => { const r = wbox.getBoundingClientRect(); split = clamp((e.clientX - r.left) / r.width, 0, 1); sl.value = String(split); drawW(); };
  wbox.addEventListener('pointerdown', (e) => { wbox.setPointerCapture(e.pointerId); drag(e); wbox.onpointermove = drag; }); wbox.addEventListener('pointerup', () => (wbox.onpointermove = null));
  wbox.addEventListener('keydown', (e) => { if (e.key === 'ArrowLeft' || e.key === 'ArrowRight') { split = clamp(split + (e.key === 'ArrowRight' ? 0.03 : -0.03), 0, 1); sl.value = String(split); drawW(); e.preventDefault(); } });
  const pickM = (e: PointerEvent) => { const r = mcv.getBoundingClientRect(); px0 = clamp(Math.floor(((e.clientX - r.left) / r.width) * 320), 0, 319); py0 = clamp(Math.floor(((e.clientY - r.top) / r.height) * 240), 0, 239); drawM(); };
  mcv.addEventListener('pointerdown', (e) => { mcv.setPointerCapture(e.pointerId); pickM(e); mcv.onpointermove = pickM; }); mcv.addEventListener('pointerup', () => (mcv.onpointermove = null));
  mcv.addEventListener('keydown', (e) => { const s = e.shiftKey ? 1 : 8; const m: Record<string, [number, number]> = { ArrowLeft: [-s, 0], ArrowRight: [s, 0], ArrowUp: [0, -s], ArrowDown: [0, s] }; const v = m[e.key]; if (v) { px0 = clamp(px0 + v[0], 0, 319); py0 = clamp(py0 + v[1], 0, 239); drawM(); e.preventDefault(); } });
  stepSl.addEventListener('input', () => { steps = +stepSl.value; playing = false; playB.textContent = 'Play march'; drawM(); });
  playB.addEventListener('click', () => { if (reduced()) { steps = steps === STEPS.length ? 0 : steps + 1; stepSl.value = String(steps); drawM(); return; } playing = !playing; if (playing && steps === STEPS.length) steps = 0; playB.textContent = playing ? 'Pause' : 'Play march'; });
  loop(mbox, (_t, dt) => { if (!playing) return; acc += dt; if (acc > 520) { acc = 0; steps++; if (steps >= STEPS.length) { steps = STEPS.length; playing = false; playB.textContent = 'Play march'; } stepSl.value = String(steps); drawM(); } });
  await load(cur);
  return true;
}
