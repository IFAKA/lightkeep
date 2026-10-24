import { FACTS } from '../config';
import { json, type Budget } from '../lib/data';
import { h, loop, fmt, fmtI, fitCanvas, clamp } from '../lib/dom';
import { PHASES } from '../lib/phases';

export default async function init(stage: HTMLElement) {
  const b = await json<Budget>('budget.json');
  if (!b || !b.frames?.length) return false;
  const N = b.frames.length, LIM = b.frame_budget_ms || FACTS.frameMs, OVER = LIM + 0.1;
  const over = b.frames.filter((f) => f.frame_ms > OVER).length;
  const cpuMax = Math.max(...b.frames.map((f) => f.cpu_ms));
  let cur = 0, playing = false, acc = 0;

  const ms = h('div', { class: 'bigms', 'aria-hidden': 'true' });
  const status = h('div', { class: 'val', role: 'status', 'aria-live': 'polite' });
  const play = h('button', { class: 'btn', type: 'button', 'aria-pressed': 'false', text: 'Replay at 30 fps' });
  const legend = h('ul', { class: 'phases' });
  const rows = PHASES.map((p) => {
    const i = h('i'); i.style.background = p.color;
    const v = h('span', { class: 'val' });
    legend.append(h('li', { title: p.note }, h('b', { style: `background:${p.color}` }), h('span', { class: 'pn', text: p.label }), h('span', { class: 'pt' }, i), v));
    return { p, i, v };
  });
  const slider = h('input', { type: 'range', min: 0, max: N - 1, value: 0, 'aria-label': 'Frame number' }) as HTMLInputElement;
  const cv = h('canvas', { class: 'spark', 'aria-hidden': 'true' });

  stage.append(
    h('div', { class: 'bud-top' },
      h('div', {}, h('div', { class: 'lbl', text: 'CPU time of this frame, on the Pico 2 model' }), ms),
      h('div', {}, status, h('div', { class: 'hint', text: `${over} of ${N} recorded frames took longer than ${LIM} ms (walking forward while turning)` }), h('div', { style: 'margin-top:10px' }, play))),
    h('div', { class: 'lbl', style: 'margin-top:18px', text: 'work by phase, against 33.3 ms (the bars overlap in time: they do not add up to the frame)' }),
    legend, cv, slider,
    h('p', { class: 'hint' }, 'Drag the graph or use ', h('span', { class: 'kbd', text: '←' }), ' ', h('span', { class: 'kbd', text: '→' }), ' on the slider. Red line: 33.3 ms. Bars: the model’s CPU time per frame; red where the frame took longer than 33.3 ms.'),
    h('div', { class: 'methods' }, h('h3', { text: 'How this is known' }), h('ul', {},
      h('li', { text: `${N} frames of one scripted walk (walk forward while turning) on a model of the Pico 2: QEMU Cortex-M33 instruction counts plus the project’s timing model. The game has never run on a board.` }),
      h('li', { text: 'The headline number is the model’s own cpu_ms for the frame. Its frame time is floored at 33.3 ms (the display pace) and lengthened when the CPU runs over.' }),
      h('li', { text: 'The phase bars are instruction counts turned into time at 250 MHz: drawing at 1.5 cycles per instruction (hot code in SRAM), update, sound and streaming at 4.4 (code in flash). Drawing is shared by the two cores and streaming runs on the second core, so the bars overlap in time and are not summed.' }),
      h('li', { text: `The 33.3 ms budget and the ${fmtI(FACTS.ramBudget)} B of RAM are fixed by the project; the build deletes a binary that is over the RAM budget.` })))
  );

  const x = cv.getContext('2d')!;
  const draw = () => {
    const W = cv.width, H = cv.height, dpr = W / cv.getBoundingClientRect().width || 1;
    x.clearRect(0, 0, W, H);
    const maxT = Math.max(LIM * 1.25, cpuMax), bw = W / N;
    for (let i = 0; i < N; i++) {
      const f = b.frames[i], hh = (f.cpu_ms / maxT) * H;
      x.fillStyle = f.frame_ms > OVER ? '#ff5a4a' : '#ffb347'; x.globalAlpha = i === cur ? 1 : 0.75;
      x.fillRect(i * bw, H - hh, Math.max(1, bw - 0.5 * dpr), hh);
    }
    x.globalAlpha = 1;
    x.fillStyle = '#f3ecdf'; x.fillRect(0, H - (LIM / maxT) * H, W, Math.max(1, dpr));
    x.fillRect(cur * bw - dpr, 0, Math.max(2, bw) + dpr, H); x.globalAlpha = 0.25; x.fillRect(cur * bw - dpr, 0, Math.max(2, bw) + dpr, H); x.globalAlpha = 1;
  };
  const set = (i: number) => {
    cur = clamp(Math.round(i), 0, N - 1); slider.value = String(cur);
    const f = b.frames[cur], late = f.frame_ms > OVER;
    ms.innerHTML = `${fmt(f.cpu_ms)}<small>ms</small>`; ms.style.color = late ? 'var(--red)' : 'var(--ink)';
    status.textContent = `frame ${f.frame} · ${late ? `over: the frame took ${fmt(f.frame_ms)} ms` : `${fmt(LIM - f.cpu_ms)} ms to spare`} · ${f.dirty_rects} dirty rect${f.dirty_rects === 1 ? '' : 's'}`;
    rows.forEach((r) => { const v = f[r.p.key]; r.i.style.width = Math.min(100, (v / LIM) * 100) + '%'; r.v.textContent = fmt(v, 1) + ' ms' + (v > LIM ? ' (over 33.3)' : ''); });
    draw();
  };
  fitCanvas(cv, draw);
  slider.addEventListener('input', () => set(+slider.value));
  const scrub = (e: PointerEvent) => { const r = cv.getBoundingClientRect(); set(((e.clientX - r.left) / r.width) * N - 0.5); };
  cv.addEventListener('pointerdown', (e) => { cv.setPointerCapture(e.pointerId); scrub(e); cv.onpointermove = scrub; });
  cv.addEventListener('pointerup', () => (cv.onpointermove = null));
  play.addEventListener('click', () => { playing = !playing; play.setAttribute('aria-pressed', String(playing)); play.textContent = playing ? 'Pause' : 'Replay at 30 fps'; });
  loop(stage, (_t, dt) => { if (!playing) return; acc += dt; while (acc >= 33.3) { acc -= 33.3; set((cur + 1) % N); } });
  set(0);
  return true;
}
