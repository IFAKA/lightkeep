import { FACTS } from '../config';
import { dataUrl, json, type Budget } from '../lib/data';
import { h, loop, fmt, fmtI, fitCanvas, clamp, more, hasFile, fit } from '../lib/dom';
import { PHASES } from '../lib/phases';
import { pal } from '../lib/pal';

export default async function init(stage: HTMLElement, hard = false) {
  const b = await json<Budget>(hard ? 'budget_hard.json' : 'budget.json');
  if (!b || !b.frames?.length) return false;
  const N = b.frames.length, LIM = b.frame_budget_ms || FACTS.frameMs, OVER = LIM + 0.1;
  const over = b.frames.filter((f) => f.frame_ms > OVER).length;
  const cpuMax = Math.max(...b.frames.map((f) => f.cpu_ms));
  let cur = 0, playing = false, acc = 0, dead = false;
  /* clips/budget_walk.mp4: the same run's own frames (pico-play --rawseq), budget frame i = video frame i, so the picture follows the playhead */
  const vurl = dataUrl(hard ? 'clips/budget_hard.mp4' : 'clips/budget_walk.mp4'), VFPS = 30;
  const hasVideo = await hasFile(vurl, 'video');
  let vid: HTMLVideoElement | null = null;
  if (hasVideo) {
    vid = h('video', { playsinline: true, muted: true, preload: 'auto', width: 640, height: 480, 'aria-label': 'The game on the model, the frame under the playhead', src: vurl }) as HTMLVideoElement;
    vid.muted = true;
  }

  const ms = h('div', { class: 'bigms', 'aria-hidden': 'true' });
  const status = h('div', { class: 'val', role: 'status', 'aria-live': 'polite' });
  const play = h('button', { class: 'chip', type: 'button', 'aria-pressed': 'false', text: 'Replay' });
  const legend = h('ul', { class: 'phases' });
  const rows = PHASES.map((p) => {
    const i = h('i'); i.style.background = p.color;
    const v = h('span', { class: 'val' });
    legend.append(h('li', { title: p.note }, h('b', { style: `background:${p.color}` }), h('span', { class: 'pn', text: p.label }), h('span', { class: 'pt' }, i), v));
    return { p, i, v };
  });
  const swap = h('button', { class: 'chip', type: 'button', text: hard ? 'Back to the walk' : 'Show me the hardest place' });
  swap.addEventListener('click', () => { dead = true; stage.replaceChildren(); stage.classList.remove('bud'); void init(stage, !hard); });
  const slider = h('input', { type: 'range', min: 0, max: N - 1, value: 0, 'aria-label': 'Frame number' }) as HTMLInputElement;
  const cv = h('canvas', { class: 'spark', 'aria-hidden': 'true' });

  const spare = h('div', { class: 'val', role: 'status', 'aria-live': 'polite' });
  stage.classList.add('bud');
  const main = h('div', { class: 'bud-main' });
  if (vid) stage.append(h('div', { class: 'bud-vid' }, fit(4 / 3, vid, h('span', { class: 'rec', text: 'The same run' })).vis));
  stage.append(main);
  main.append(
    h('div', { class: 'bud-top' },
      h('div', {}, h('div', { class: 'lbl', text: 'CPU time, this frame' }), ms),
      h('div', {}, h('div', { class: 'lbl', text: 'RAM budget' }), h('div', { class: 'bigms ram', text: fmtI(FACTS.ramBudget), 'aria-label': `${fmtI(FACTS.ramBudget)} bytes` }, h('small', { text: 'B' }))),
      h('div', { class: 'bud-side' }, status, spare, play, swap)),
    h('div', { class: 'vis fill' }, cv), slider,
    legend,
    more(`${over} of ${N} recorded frames took longer than ${LIM} ms (${hard ? 'swimming and turning against a cliff under water, the worst of the places tried' : 'walking forward while turning'}). Red line: ${LIM} ms. Bars: the model's CPU time per frame; red where the frame took longer.`,
      'The phase bars overlap in time, so they do not add up to the frame, and each is shown against 33.3 ms.',
      'Drag the graph, or use the arrow keys on the slider.',
      vid ? 'The numbers and the picture are one recorded run on a model of the Pico 2: the picture is that run’s own frames, one for each bar, taken from the model’s screen. It is not a live feed and not a real board.' : 'The numbers are replayed from a recorded walk on a model of the Pico 2. They are not a live feed and not a real board.',
      h('div', { class: 'methods' }, h('h3', { text: 'How this is known' }), h('ul', {},
        h('li', { text: `${N} frames of one scripted walk (walk forward while turning) on a model of the Pico 2: QEMU Cortex-M33 instruction counts plus the project’s timing model. On the real board, over a night at the lowest detail, 99 of 100 frames took 32.9 ms or less.` }),
        h('li', { text: 'The headline number is the model’s own cpu_ms for the frame. Its frame time is floored at 33.3 ms (the display pace) and lengthened when the CPU runs over.' }),
        h('li', { text: 'The phase bars are instruction counts turned into time at 250 MHz: drawing at 1.5 cycles per instruction (hot code in SRAM), update, sound and streaming at 4.4 (code in flash). Drawing is shared by the two cores and streaming runs on the second core, so the bars overlap in time and are not summed.' }),
        h('li', { text: `The 33.3 ms budget and the ${fmtI(FACTS.ramBudget)} B of RAM are fixed by the project; the build deletes a binary that is over the RAM budget.` })))));

  const x = cv.getContext('2d')!;
  const draw = () => {
    const P = pal(), W = cv.width, H = cv.height, dpr = W / cv.getBoundingClientRect().width || 1;
    x.imageSmoothingEnabled = false;
    x.clearRect(0, 0, W, H);
    const maxT = Math.max(LIM * 1.25, cpuMax), bw = W / N;
    for (let i = 0; i < N; i++) {
      const f = b.frames[i], hh = (f.cpu_ms / maxT) * H;
      x.fillStyle = f.frame_ms > OVER ? P.bad : P.title; x.globalAlpha = i === cur ? 1 : 0.75;
      x.fillRect(i * bw, H - hh, Math.max(1, bw - 0.5 * dpr), hh);
    }
    x.globalAlpha = 1;
    x.fillStyle = P.text; x.fillRect(0, H - (LIM / maxT) * H, W, Math.max(2, 2 * dpr));
    x.globalAlpha = 0.35; x.fillRect(cur * bw - dpr, 0, Math.max(2, bw) + dpr, H); x.globalAlpha = 1;
  };
  const set = (i: number) => {
    cur = clamp(Math.round(i), 0, N - 1); slider.value = String(cur);
    const f = b.frames[cur], late = f.frame_ms > OVER;
    ms.innerHTML = `${fmt(f.cpu_ms)}<small>ms</small>`; ms.style.color = late ? 'var(--bad)' : 'var(--text)';
    status.textContent = `Frame ${f.frame}`; spare.textContent = late ? `Over: ${fmt(f.frame_ms)} ms` : `${fmt(LIM - f.cpu_ms)} ms to spare`; spare.style.color = late ? 'var(--bad)' : 'var(--good)';
    rows.forEach((r) => { const v = f[r.p.key]; r.i.style.width = Math.min(100, (v / LIM) * 100) + '%'; r.v.textContent = fmt(v, 1) + ' ms' + (v > LIM ? ' (over)' : ''); });
    if (vid && vid.readyState > 0) vid.currentTime = (cur + 0.5) / VFPS;
    draw();
  };
  if (vid) vid.addEventListener('loadedmetadata', () => set(cur), { once: true });
  fitCanvas(cv, draw);
  slider.addEventListener('input', () => set(+slider.value));
  const scrub = (e: PointerEvent) => { const r = cv.getBoundingClientRect(); set(((e.clientX - r.left) / r.width) * N - 0.5); };
  cv.addEventListener('pointerdown', (e) => { cv.setPointerCapture(e.pointerId); scrub(e); cv.onpointermove = scrub; });
  cv.addEventListener('pointerup', () => (cv.onpointermove = null));
  play.addEventListener('click', () => { playing = !playing; play.setAttribute('aria-pressed', String(playing)); play.textContent = playing ? 'Pause' : 'Replay'; });
  loop(stage, (_t, dt) => { if (dead || !playing) return; acc += dt; while (acc >= 33.3) { acc -= 33.3; set((cur + 1) % N); } });
  // open on a typical frame (the one nearest the median), never on a spike: the worst frames are one drag away
  const med = [...b.frames.map((f) => f.cpu_ms)].sort((x, y) => x - y)[Math.floor(N / 2)];
  set(b.frames.reduce((best, f, i) => (Math.abs(f.cpu_ms - med) < Math.abs(b.frames[best].cpu_ms - med) ? i : best), 0));
  return true;
}
