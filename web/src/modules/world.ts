import { dataUrl, json, type World } from '../lib/data';
import { h, loop, fitCanvas, clamp, fmt, fmtI, reduced, more, hasFile, whenVisible } from '../lib/dom';

const cum = (a: number[]) => { let s = 0; return a.map((v) => (s += v)); };

/**
 * Game view (clips/world_walk.mp4, frame n = world.json tick n) beside the top-down map of the same walk.
 * The video is the clock: the map is drawn from video.currentTime, so play, pause and scrub keep both in step.
 * Without the video the map runs on its own clock.
 */
export default async function init(stage: HTMLElement) {
  const w = await json<World>('world.json');
  if (!w?.d_player_x100?.length) return false;
  const N = w.ticks, C = w.constants, WIN = C.WIN, FARB = C.FAR_C * C.FAR_S, HZ = w.tick_hz || 30;
  const px = cum(w.d_player_x100).map((v) => v / 100), pz = cum(w.d_player_z100).map((v) => v / 100);
  const ox = cum(w.d_window_ox), oz = cum(w.d_window_oz), fx = cum(w.d_far_cx0), fz = cum(w.d_far_cz0);
  const vurl = dataUrl('clips/world_walk.mp4');
  const hasVideo = await hasFile(vurl, 'video');
  let cur = 0, playing = !reduced(), acc = 0;

  const cv = h('canvas', { class: 'wlcv', role: 'img', 'aria-label': 'Top-down map of the made window of columns, the far grid and the fog ring around the player' });
  const slider = h('input', { type: 'range', min: 0, max: N - 1, value: 0, 'aria-label': 'Position in the walk' }) as HTMLInputElement;
  const play = h('button', { class: 'btn', type: 'button', 'aria-pressed': 'false', text: 'Pause' });
  const stats = h('dl', { class: 'bigstats' });
  const read = h('dl', { class: 'insp' });
  const key = h('ul', { class: 'keyrow' },
    h('li', {}, h('b', { style: 'background:#ffb347' }), 'Made'),
    h('li', {}, h('b', { style: 'background:#62d2c0' }), 'Far grid'),
    h('li', {}, h('b', { style: 'background:transparent;border:1px dashed #b7aa95;border-radius:50%' }), 'Fog'),
    h('li', {}, h('b', { style: 'background:#f3ecdf;border-radius:50%' }), 'You'));

  let v: HTMLVideoElement | null = null;
  const pair = h('div', { class: hasVideo ? 'wl-pair' : 'wl-pair solo' });
  if (hasVideo) {
    v = h('video', { playsinline: true, muted: true, loop: true, preload: 'metadata', width: 960, height: 720, 'aria-label': 'Recording of the real engine: the walk the map follows', src: vurl }) as HTMLVideoElement;
    v.muted = true;
    pair.append(h('figure', {}, h('div', { class: 'wl-view' }, v, h('span', { class: 'rec', text: 'Game view' })), h('figcaption', { class: 'lbl', text: 'What you see' })));
  }
  pair.append(h('figure', {}, h('div', { class: 'wl-view' }, cv), h('figcaption', { class: 'lbl', text: 'What is made' })));
  stage.append(pair, key,
    h('div', { class: 'ctl' }, play, slider), stats,
    more('The engine keeps no stored blocks and no world file: terrain is worked out from the seed and the column. What is in memory is one ' + WIN + ' x ' + WIN + ' window of columns.',
      'Walk a block and one row of ' + WIN + ' is made on the second core while the row left behind is dropped. At the start the window is made as a growing square while the fog hides the unmade ring.',
      `Orange: the made columns inside the ${WIN} x ${WIN} window (its frame is outlined; inside it, the unmade ring). Teal: the far grid, ${C.FAR_C} x ${C.FAR_C} cells of ${C.FAR_S} x ${C.FAR_S} blocks. Dashed circle: where the fog is whole. White: the player and the last 60 ticks of path.`,
      `Recording: seed ${w.seed}, ${N} ticks at ${HZ} per second, read straight from the game's own state each tick. The map is drawn from the video's time, so the two stay in step.`,
      read));

  const x = cv.getContext('2d')!;
  const draw = () => {
    const W = cv.width, H = cv.height; x.clearRect(0, 0, W, H);
    const span = 66, s = Math.min(W, H) / (span * 2), k = W / 900 + 0.5;
    const X = (bx: number) => W / 2 + (bx - px[cur]) * s, Z = (bz: number) => H / 2 + (bz - pz[cur]) * s;
    const gx = fx[cur] * C.FAR_S, gz = fz[cur] * C.FAR_S, madeFar = 1 - w.far_empty[cur] / (C.FAR_C * C.FAR_C);
    x.fillStyle = '#62d2c0'; x.globalAlpha = 0.1 + 0.3 * madeFar; x.fillRect(X(gx), Z(gz), FARB * s, FARB * s); x.globalAlpha = 1;
    x.strokeStyle = '#62d2c0'; x.lineWidth = 1; x.strokeRect(X(gx) + 0.5, Z(gz) + 0.5, FARB * s, FARB * s);
    const wx = ox[cur], wz = oz[cur];
    x.fillStyle = '#ffb347'; x.globalAlpha = 0.82;
    const mx0 = wx + w.cut_xlo[cur], mx1 = wx + WIN - w.cut_xhi[cur], mz0 = wz + w.cut_zlo[cur], mz1 = wz + WIN - w.cut_zhi[cur];
    x.fillRect(X(mx0), Z(mz0), Math.max(0, (mx1 - mx0) * s), Math.max(0, (mz1 - mz0) * s)); x.globalAlpha = 1;
    x.strokeStyle = '#ffb347'; x.lineWidth = 2; x.strokeRect(X(wx), Z(wz), WIN * s, WIN * s);
    x.strokeStyle = '#b7aa95'; x.lineWidth = 1.5; x.setLineDash([6, 5]); x.beginPath(); x.arc(W / 2, H / 2, w.fog_end[cur] * s, 0, 7); x.stroke(); x.setLineDash([]);
    x.strokeStyle = '#f3ecdf'; x.lineWidth = 2 * k; x.beginPath();
    const a0 = Math.max(0, cur - 60); for (let i = a0; i <= cur; i++) i === a0 ? x.moveTo(X(px[i]), Z(pz[i])) : x.lineTo(X(px[i]), Z(pz[i]));
    x.stroke(); x.fillStyle = '#f3ecdf'; x.beginPath(); x.arc(W / 2, H / 2, 4.5 * k, 0, 7); x.fill();
  };
  const stat = (label: string, val: string) => h('div', {}, h('dd', { text: val }), h('dt', { text: label }));
  const set = (i: number) => {
    cur = clamp(Math.round(i), 0, N - 1); slider.value = String(cur);
    stats.replaceChildren(stat('window made', `${w.window_percent_made[cur]}%`), stat('fog ends (blocks)', String(w.fog_end[cur])));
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
  const isPlaying = () => (v ? !v.paused : playing);
  const sync = () => { const on = isPlaying(); play.setAttribute('aria-pressed', String(on)); play.textContent = on ? 'Pause' : 'Play'; };
  const toggle = () => { if (v) { if (v.paused) void v.play().catch(() => {}); else v.pause(); } else playing = !playing; sync(); };
  fitCanvas(cv, draw);
  slider.addEventListener('input', () => { const i = +slider.value; if (v) { v.pause(); v.currentTime = i / HZ; } else playing = false; set(i); sync(); });
  play.addEventListener('click', toggle);
  stage.addEventListener('keydown', (e) => { const t = e.target as HTMLElement; if (e.key === ' ' && t.tagName !== 'BUTTON' && t.tagName !== 'INPUT' && t.tagName !== 'SUMMARY') { e.preventDefault(); toggle(); } });

  if (v) {
    const vv = v;
    v.addEventListener('play', sync); v.addEventListener('pause', sync);
    v.addEventListener('click', toggle);
    whenVisible(stage, (on) => { if (on && !reduced()) void vv.play().catch(() => {}); else vv.pause(); }, '-10% 0px');
    loop(stage, () => { const t = Math.round(vv.currentTime * HZ); if (t !== cur) set(t); });
  } else {
    loop(stage, (_t, dt) => { if (!playing) return; acc += dt; while (acc >= 1000 / HZ) { acc -= 1000 / HZ; set(cur + 1 >= N ? 0 : cur + 1); } });
  }
  set(0); sync();
  return true;
}
