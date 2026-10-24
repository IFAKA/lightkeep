import { json, type World } from '../lib/data';
import { h, loop, fitCanvas, clamp, fmt, fmtI } from '../lib/dom';

const cum = (a: number[]) => { let s = 0; return a.map((v) => (s += v)); };

export default async function init(stage: HTMLElement) {
  const w = await json<World>('world.json');
  if (!w?.d_player_x100?.length) return false;
  const N = w.ticks, C = w.constants, WIN = C.WIN, FARB = C.FAR_C * C.FAR_S;
  const px = cum(w.d_player_x100).map((v) => v / 100), pz = cum(w.d_player_z100).map((v) => v / 100);
  const ox = cum(w.d_window_ox), oz = cum(w.d_window_oz), fx = cum(w.d_far_cx0), fz = cum(w.d_far_cz0);
  let cur = 0, playing = true, speed = 1, acc = 0;

  const cv = h('canvas', { class: 'wlcv', role: 'img', 'aria-label': 'Top-down map of the made window of columns, the far grid and the fog ring around the player' });
  const slider = h('input', { type: 'range', min: 0, max: N - 1, value: 0, 'aria-label': 'Recording tick' }) as HTMLInputElement;
  const play = h('button', { class: 'btn', type: 'button', 'aria-pressed': 'true', text: 'Pause' });
  const spd = h('div', { class: 'seg', role: 'radiogroup', 'aria-label': 'Replay speed' });
  const spB = [1, 2, 4].map((s) => { const b = h('button', { type: 'button', role: 'radio', 'aria-checked': String(s === 1), text: s + 'x' }); b.addEventListener('click', () => { speed = s; spB.forEach((x, i) => x.setAttribute('aria-checked', String([1, 2, 4][i] === s))); }); spd.append(b); return b; });
  const read = h('dl', { class: 'insp' });
  const keyList = h('ul', { class: 'keyrow' },
    h('li', {}, h('b', { style: 'background:#ffb347' }), `made columns (the ${WIN} x ${WIN} window)`),
    h('li', {}, h('b', { style: 'background:transparent;border:1px solid #ffb347' }), 'the window\'s frame; inside it, the unmade ring'),
    h('li', {}, h('b', { style: 'background:#62d2c0' }), `far grid: ${C.FAR_C} x ${C.FAR_C} cells of ${C.FAR_S} x ${C.FAR_S} blocks`),
    h('li', {}, h('b', { style: 'background:transparent;border:1px dashed #b7aa95;border-radius:50%' }), 'fog end: where the fog is whole'),
    h('li', {}, h('b', { style: 'background:#f3ecdf;border-radius:50%' }), 'the player and the last 60 ticks of path'));
  stage.append(h('div', { class: 'wl-wrap' },
    h('div', {}, cv, h('div', { class: 'ctl' }, play, slider)),
    h('div', {}, h('div', { class: 'lbl', text: `recording · seed ${w.seed} · ${N} ticks at ${w.tick_hz} per second` }), read, h('div', { style: 'margin:14px 0' }, spd), keyList,
      h('p', { class: 'hint', text: 'Space plays or pauses. Drag the slider to scrub. Read straight from the game\'s own state each tick.' }),
      h('p', { class: 'hint', text: `The engine keeps no stored blocks and no world file: terrain is worked out from the seed and the column. What is in memory is one ${WIN} x ${WIN} window of columns. Walk a block and one row of ${WIN} is made on the second core while the row left behind is dropped. At the start the window is made as a growing square while the fog hides the unmade ring.` }))));

  const x = cv.getContext('2d')!;
  const draw = () => {
    const W = cv.width, H = cv.height; x.clearRect(0, 0, W, H);
    const span = 66, s = Math.min(W, H) / (span * 2), k = W / 900 + 0.5;
    const X = (bx: number) => W / 2 + (bx - px[cur]) * s, Z = (bz: number) => H / 2 + (bz - pz[cur]) * s;
    // far grid
    const gx = fx[cur] * C.FAR_S, gz = fz[cur] * C.FAR_S, madeFar = 1 - w.far_empty[cur] / (C.FAR_C * C.FAR_C);
    x.fillStyle = '#62d2c0'; x.globalAlpha = 0.1 + 0.3 * madeFar; x.fillRect(X(gx), Z(gz), FARB * s, FARB * s); x.globalAlpha = 1;
    x.strokeStyle = '#62d2c0'; x.lineWidth = 1; x.strokeRect(X(gx) + 0.5, Z(gz) + 0.5, FARB * s, FARB * s);
    // window, made box
    const wx = ox[cur], wz = oz[cur];
    x.fillStyle = '#ffb347'; x.globalAlpha = 0.82;
    const mx0 = wx + w.cut_xlo[cur], mx1 = wx + WIN - w.cut_xhi[cur], mz0 = wz + w.cut_zlo[cur], mz1 = wz + WIN - w.cut_zhi[cur];
    x.fillRect(X(mx0), Z(mz0), Math.max(0, (mx1 - mx0) * s), Math.max(0, (mz1 - mz0) * s)); x.globalAlpha = 1;
    x.strokeStyle = '#ffb347'; x.lineWidth = 2; x.strokeRect(X(wx), Z(wz), WIN * s, WIN * s);
    // fog ring
    x.strokeStyle = '#b7aa95'; x.lineWidth = 1.5; x.setLineDash([6, 5]); x.beginPath(); x.arc(W / 2, H / 2, w.fog_end[cur] * s, 0, 7); x.stroke(); x.setLineDash([]);
    x.fillStyle = '#b7aa95'; x.font = `${Math.round(11 * k)}px JetBrains Mono, monospace`; x.fillText(`fog ${w.fog_end[cur]}`, W / 2 + w.fog_end[cur] * s * 0.72 + 4, H / 2 - w.fog_end[cur] * s * 0.72 - 4);
    // path
    x.strokeStyle = '#f3ecdf'; x.lineWidth = 2 * k; x.beginPath();
    const a0 = Math.max(0, cur - 60); for (let i = a0; i <= cur; i++) i === a0 ? x.moveTo(X(px[i]), Z(pz[i])) : x.lineTo(X(px[i]), Z(pz[i]));
    x.stroke(); x.fillStyle = '#f3ecdf'; x.beginPath(); x.arc(W / 2, H / 2, 4.5 * k, 0, 7); x.fill();
  };
  const set = (i: number) => {
    cur = clamp(Math.round(i), 0, N - 1); slider.value = String(cur);
    const rows: [string, string][] = [
      ['tick', `${cur} / ${N - 1}`], ['player', `${fmt(px[cur])}, ${fmt(pz[cur])}`],
      ['window made', `${w.window_percent_made[cur]}%${w.arriving[cur] ? ' (arriving)' : ''}`],
      ['unmade at the sides', `W ${w.cut_xlo[cur]} · E ${w.cut_xhi[cur]} · N ${w.cut_zlo[cur]} · S ${w.cut_zhi[cur]} rows`],
      ['far grid empty', `${fmtI(w.far_empty[cur])} of ${fmtI(C.FAR_C * C.FAR_C)} cells`],
      ['fog end', `${w.fog_end[cur]} blocks`], ['far view', w.governor_far[cur] ? 'drawn' : 'dropped by the governor'],
    ];
    read.replaceChildren(...rows.flatMap(([a, b]) => [h('dt', { text: a }), h('dd', { text: b })]));
    draw();
  };
  const sync = () => { play.setAttribute('aria-pressed', String(playing)); play.textContent = playing ? 'Pause' : 'Play'; };
  fitCanvas(cv, draw);
  slider.addEventListener('input', () => { playing = false; sync(); set(+slider.value); });
  play.addEventListener('click', () => { playing = !playing; sync(); });
  stage.addEventListener('keydown', (e) => { if (e.key === ' ' && (e.target as HTMLElement).tagName !== 'BUTTON' && (e.target as HTMLElement).tagName !== 'INPUT') { e.preventDefault(); playing = !playing; sync(); } });
  loop(stage, (_t, dt) => { if (!playing) return; acc += dt * speed; while (acc >= 1000 / w.tick_hz) { acc -= 1000 / w.tick_hz; set(cur + 1 >= N ? 0 : cur + 1); } });
  set(0);
  return true;
}
