import { json, type Textures } from '../lib/data';
import { h, loop, hexOf, reduced, clamp, more } from '../lib/dom';

export default async function init(stage: HTMLElement) {
  const t = await json<Textures>('textures.json');
  if (!t?.tiles?.length) return false;
  let ti = 0, si = 0, playing = false, diff = false, acc = 0, hover = -1;
  const tiles = t.tiles, S = () => t.tile_size || 16;

  const big = h('canvas', { class: 'txbig px', tabindex: 0, role: 'img', 'aria-label': 'Tile at the current growth step. Arrow keys move the pixel cursor.' });
  const pv = h('canvas', { class: 'tilepv px', 'aria-hidden': 'true' });
  const list = h('div', { class: 'tiles', role: 'group', 'aria-label': 'Tiles' });
  const sl = h('input', { type: 'range', min: 0, max: 1, step: 1, value: 0, 'aria-label': 'Growth step' }) as HTMLInputElement;
  const play = h('button', { class: 'btn', type: 'button', text: 'Grow it' });
  const dbtn = h('button', { class: 'btn', type: 'button', 'aria-pressed': 'false', text: 'What changed' });
  const info = h('div', { class: 'val', role: 'status', 'aria-live': 'polite' }), proc = h('p', { text: '' }), px = h('div', { class: 'hint', 'aria-live': 'off' });
  const thumbs = tiles.map((tl, i) => { const c = h('canvas', { width: t.tile_size || 16, height: t.tile_size || 16, 'aria-hidden': 'true' }); const b = h('button', { type: 'button', 'aria-pressed': String(i === 0) }, c, tl.name); b.addEventListener('click', () => { ti = i; si = 0; playing = false; upd(); }); list.append(b); return { b, c }; });
  stage.append(h('div', { class: 'tx-grid' }, big, h('div', {}, list, h('div', { style: 'margin-top:22px' }, sl,
    h('div', { style: 'display:flex;gap:10px;margin:10px 0;flex-wrap:wrap' }, play, dbtn), info, px),
    h('div', { class: 'lbl', style: 'margin-top:22px', text: 'In the world' }), pv)),
    more(proc, 'Hover the tile, or use the arrow keys on it, for a pixel colour. "What changed" dims the pixels that did not change in the last step. The tile is shown 3 x 3, as it lies in the world.'));

  const img = (tl: Textures['tiles'][number], s: number, mark: Textures['tiles'][number]['steps'][number] | null) => {
    const n = t.tile_size || 16, d = new ImageData(n, n), cur = tl.steps[s].rgb;
    for (let i = 0; i < n * n; i++) {
      let r = cur[i * 3], g = cur[i * 3 + 1], b = cur[i * 3 + 2];
      if (mark) { const same = mark.rgb[i * 3] === r && mark.rgb[i * 3 + 1] === g && mark.rgb[i * 3 + 2] === b; if (same) { r *= 0.35; g *= 0.35; b *= 0.35; } }
      d.data.set([r, g, b, 255], i * 4);
    }
    return d;
  };
  const tmp = document.createElement('canvas');
  function draw() {
    const tl = tiles[ti], n = S(), W = big.width = 512, c = big.getContext('2d')!; big.height = W;
    c.imageSmoothingEnabled = false; tmp.width = n; tmp.height = n;
    tmp.getContext('2d')!.putImageData(img(tl, si, diff && si > 0 ? tl.steps[si - 1] : null), 0, 0); c.drawImage(tmp, 0, 0, W, W);
    if (hover >= 0) { const cs = W / n, x = (hover % n) * cs, y = Math.floor(hover / n) * cs; c.strokeStyle = '#ffb347'; c.lineWidth = 3; c.strokeRect(x + 1.5, y + 1.5, cs - 3, cs - 3); }
    const p = pv.getContext('2d')!; pv.width = pv.height = 96; p.imageSmoothingEnabled = false;
    tmp.getContext('2d')!.putImageData(img(tl, si, null), 0, 0); for (let a = 0; a < 3; a++) for (let b = 0; b < 3; b++) p.drawImage(tmp, a * 32, b * 32, 32, 32);
    thumbs.forEach((th, i) => { th.c.getContext('2d')!.putImageData(img(tiles[i], i === ti ? si : tiles[i].steps.length - 1, null), 0, 0); th.b.setAttribute('aria-pressed', String(i === ti)); });
  }
  function upd() {
    const tl = tiles[ti], n = tl.steps.length; sl.max = String(n - 1); si = clamp(si, 0, n - 1); sl.value = String(si);
    let ch = 0; if (si > 0) for (let i = 0; i < S() * S(); i++) for (let k = 0; k < 3; k++) if (tl.steps[si].rgb[i * 3 + k] !== tl.steps[si - 1].rgb[i * 3 + k]) { ch++; break; }
    info.textContent = `${tl.name} · step ${si + 1} of ${n}${si ? ' · ' + ch + ' pixels changed' : ''}`; info.title = `${tl.unit.replace(/_/g, ' ').trim() || 'step'} ${tl.steps[si].step}`;
    proc.textContent = tl.name + ': ' + tl.process + '. Recorded from the game\'s own grow code; the last step is the tile the game uses.';
    play.textContent = playing ? 'Pause' : si === n - 1 ? 'Grow it again' : 'Grow it'; draw();
  }
  sl.addEventListener('input', () => { si = +sl.value; playing = false; upd(); });
  dbtn.addEventListener('click', () => { diff = !diff; dbtn.setAttribute('aria-pressed', String(diff)); draw(); });
  play.addEventListener('click', () => { if (reduced()) { si = (si + 1) % tiles[ti].steps.length; upd(); return; } playing = !playing; if (playing && si === tiles[ti].steps.length - 1) si = 0; upd(); });
  const at = (e: PointerEvent) => { const r = big.getBoundingClientRect(), n = S(); hover = clamp(Math.floor(((e.clientY - r.top) / r.height) * n), 0, n - 1) * n + clamp(Math.floor(((e.clientX - r.left) / r.width) * n), 0, n - 1); show(); };
  const show = () => { const n = S(), v = tiles[ti].steps[si].rgb, i = hover; px.textContent = i < 0 ? '' : `pixel ${i % n}, ${Math.floor(i / n)} · ${hexOf([v[i * 3], v[i * 3 + 1], v[i * 3 + 2]])}`; draw(); };
  big.addEventListener('pointermove', at); big.addEventListener('pointerleave', () => { hover = -1; show(); });
  big.addEventListener('keydown', (e) => { const n = S(), d: Record<string, number> = { ArrowLeft: -1, ArrowRight: 1, ArrowUp: -n, ArrowDown: n }; if (d[e.key] !== undefined) { hover = clamp((hover < 0 ? 0 : hover) + d[e.key], 0, n * n - 1); show(); e.preventDefault(); } });
  loop(stage, (_t, dt) => { if (!playing) return; acc += dt; if (acc > 650) { acc = 0; if (si < tiles[ti].steps.length - 1) si++; else playing = false; upd(); } });
  upd(); show();
  return true;
}
