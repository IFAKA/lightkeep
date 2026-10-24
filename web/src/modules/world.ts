import { json, type World } from '../lib/data';
import { h, loop, fitCanvas, clamp, fmt } from '../lib/dom';

export default async function init(stage: HTMLElement) {
  const w = await json<World>('world.json');
  if (!w?.ticks?.length) return false;
  const T = w.ticks, N = T.length, C = w.chunk || 16, FS = w.fog_start ?? 20, FE = w.fog_end ?? 56;
  let cur = 0, playing = true, speed = 1, acc = 0;
  const key = (c: number[]) => c[0] + ',' + c[1];
  const sets = T.map((t) => new Set(t.made.map(key)));

  const cv = h('canvas', { class: 'wlcv', role: 'img', 'aria-label': 'Top-down map of made chunks around the player' });
  const slider = h('input', { type: 'range', min: 0, max: N - 1, value: 0, 'aria-label': 'Recording tick' }) as HTMLInputElement;
  const play = h('button', { class: 'btn', type: 'button', 'aria-pressed': 'true', text: 'Pause' });
  const spd = h('div', { class: 'seg', role: 'radiogroup', 'aria-label': 'Replay speed' });
  const spB = [1, 2, 4].map((s) => { const b = h('button', { type: 'button', role: 'radio', 'aria-checked': String(s === 1), text: s + 'x' }); b.addEventListener('click', () => { speed = s; spB.forEach((x, i) => x.setAttribute('aria-checked', String([1, 2, 4][i] === s))); }); spd.append(b); return b; });
  const read = h('dl', { class: 'insp' });
  const live = h('div', { class: 'sr', role: 'status', 'aria-live': 'off' });
  const keyList = h('ul', { class: 'keyrow' },
    h('li', {}, h('b', { style: 'background:#ffb347' }), 'made chunk'),
    h('li', {}, h('b', { style: 'background:#fff3c8' }), 'made this tick'),
    h('li', {}, h('b', { style: 'background:transparent;border:1px dashed #ff7a8a' }), 'dropped this tick'),
    h('li', {}, h('b', { style: 'background:#62d2c0' }), 'player and path'),
    h('li', {}, h('b', { style: 'background:transparent;border:1px solid #b7aa95;border-radius:50%' }), `${FS} blocks: fog starts`),
    h('li', {}, h('b', { style: 'background:transparent;border:1px dashed #b7aa95;border-radius:50%' }), `${FE} blocks: fog ends (far view's reach)`));
  stage.append(h('div', { class: 'wl-wrap' },
    h('div', {}, cv, h('div', { class: 'ctl' }, play, slider)),
    h('div', {}, h('div', { class: 'lbl', text: 'recording' }), h('div', { class: 'big', text: `seed ${w.seed}` }), read, h('div', { style: 'margin:14px 0' }, spd), keyList, h('p', { class: 'hint', text: 'Space plays or pauses. Drag the slider to scrub.' }), live)));

  const x = cv.getContext('2d')!;
  const draw = () => {
    const W = cv.width, H = cv.height; x.clearRect(0, 0, W, H);
    const t = T[cur], prev = sets[Math.max(0, cur - 1)], now = sets[cur];
    const span = Math.max(FE * 1.25, 60), px = W / (span * 2), [pxw, pzw] = t.player; // pixels per block, view centred on the player
    const sx = (bx: number) => W / 2 + (bx - pxw) * px, sz = (bz: number) => H / 2 + (bz - pzw) * px, cs = C * px;
    x.fillStyle = 'rgba(255,255,255,.04)'; x.lineWidth = 1;
    for (const k of now) {
      const [cx, cz] = k.split(',').map(Number), fresh = !prev.has(k);
      x.fillStyle = fresh ? '#fff3c8' : '#ffb347'; x.globalAlpha = fresh ? 1 : 0.72;
      x.fillRect(sx(cx * C) + 1, sz(cz * C) + 1, cs - 2, cs - 2);
    }
    x.globalAlpha = 1; x.strokeStyle = '#ff7a8a'; x.setLineDash([4, 3]);
    for (const k of prev) if (!now.has(k)) { const [cx, cz] = k.split(',').map(Number); x.strokeRect(sx(cx * C) + 1.5, sz(cz * C) + 1.5, cs - 3, cs - 3); }
    // fog rings
    x.strokeStyle = '#b7aa95'; x.setLineDash([]); x.beginPath(); x.arc(W / 2, H / 2, FS * px, 0, 7); x.stroke();
    x.setLineDash([6, 5]); x.beginPath(); x.arc(W / 2, H / 2, FE * px, 0, 7); x.stroke(); x.setLineDash([]);
    // path
    x.strokeStyle = '#62d2c0'; x.lineWidth = 2 * (W / 900 + 0.5); x.beginPath();
    for (let i = Math.max(0, cur - 60); i <= cur; i++) { const [a, b] = T[i].player; i === Math.max(0, cur - 60) ? x.moveTo(sx(a), sz(b)) : x.lineTo(sx(a), sz(b)); }
    x.stroke(); x.fillStyle = '#62d2c0'; x.beginPath(); x.arc(W / 2, H / 2, 5 * (W / 900 + 0.6), 0, 7); x.fill();
    x.fillStyle = '#b7aa95'; x.font = `${Math.round(11 * (W / 900 + 0.5))}px JetBrains Mono, monospace`; x.fillText(`${FS}`, W / 2 + FS * px + 4, H / 2 - 4); x.fillText(`${FE}`, W / 2 + FE * px + 4, H / 2 - 4);
  };
  const set = (i: number) => {
    cur = clamp(Math.round(i), 0, N - 1); slider.value = String(cur);
    const prev = sets[Math.max(0, cur - 1)], now = sets[cur]; let add = 0, drop = 0; for (const k of now) if (!prev.has(k)) add++; for (const k of prev) if (!now.has(k)) drop++;
    read.replaceChildren(...[['tick', `${T[cur].t} / ${T[N - 1].t}`], ['player', `${fmt(T[cur].player[0])}, ${fmt(T[cur].player[1])}`], ['chunks made', String(now.size)], ['made now', '+' + add], ['dropped now', '-' + drop]].flatMap(([k, v]) => [h('dt', { text: k }), h('dd', { text: v })]));
    live.textContent = '';
    draw();
  };
  fitCanvas(cv, draw);
  slider.addEventListener('input', () => { playing = false; sync(); set(+slider.value); });
  const sync = () => { play.setAttribute('aria-pressed', String(playing)); play.textContent = playing ? 'Pause' : 'Play'; };
  play.addEventListener('click', () => { playing = !playing; sync(); });
  stage.addEventListener('keydown', (e) => { if (e.key === ' ' && (e.target as HTMLElement).tagName !== 'BUTTON') { e.preventDefault(); playing = !playing; sync(); } });
  loop(stage, (_t, dt) => { if (!playing) return; acc += dt * speed; while (acc >= 100) { acc -= 100; set(cur + 1 >= N ? 0 : cur + 1); } });
  set(0);
  return true;
}
