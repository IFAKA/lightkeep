import { FACTS } from '../config';
import { json, type Dist, type DistSetting } from '../lib/data';
import { h, fitCanvas, fmt, fmtI, clamp } from '../lib/dom';

const GROUP_ORDER = ['far', 'dist', 'fog', 'gov'];
const GROUP_NAME: Record<string, string> = { far: 'far view', dist: 'real-block distance', fog: 'fog end', gov: 'governor level' };

export default async function init(stage: HTMLElement) {
  const d = await json<Dist>('distance.json');
  if (!d?.settings?.length) return false;
  const set = [...d.settings].sort((a, b) => GROUP_ORDER.indexOf(a.group) - GROUP_ORDER.indexOf(b.group));
  const maxSteps = Math.max(...set.map((s) => s.meadow.steps)), maxMs = Math.max(...set.map((s) => s.pico_still_draw_ms.median));
  let idx = Math.max(0, set.findIndex((s) => s.id === 'far_on_d20'));

  const cv = h('canvas', { class: 'farcv', role: 'img', 'aria-label': 'Top-down schematic of real-block distance, far grid reach and fog end for the chosen setting' });
  const dial = h('input', { type: 'range', min: 0, max: set.length - 1, step: 1, value: idx, 'aria-label': 'Measured setting' }) as HTMLInputElement;
  const name = h('div', { class: 'big', role: 'status', 'aria-live': 'polite' }), flags = h('div', { class: 'hint' });
  const hostRows = h('dl', { class: 'insp' }), picoRows = h('dl', { class: 'insp' });
  const finding = h('p', { class: 'hint', role: 'note' });
  const list = h('ul', { class: 'covrows', style: '--lw:300px' });
  const btn = set.map((s, i) => { const b = h('button', { type: 'button', text: s.label, 'aria-pressed': String(i === idx) }); b.addEventListener('click', () => pick(i)); const t = h('span', { class: 't' }, h('i')); (t.firstChild as HTMLElement).style.transform = `scaleX(${s.pico_still_draw_ms.median / maxMs})`; list.append(h('li', {}, b, t, h('span', { text: fmt(s.pico_still_draw_ms.median) + ' ms' }))); return b; });
  stage.append(h('div', { class: 'grid2' }, cv,
    h('div', { class: 'dial' },
      h('div', {}, h('div', { class: 'lbl', text: `${set.length} real builds, one compile flag each` }), dial, name, flags),
      h('div', {}, h('div', { class: 'lbl', text: 'host counters: one frame, meadow camera, seed 4242' }), hostRows),
      h('div', {}, h('div', { class: 'lbl', text: 'Pico 2 model: a still scene, different camera (never compare with the column above)' }), picoRows),
      finding,
      h('p', { class: 'hint', text: `Real-block distance tops out at ${FACTS.nearBlocks} blocks: a larger value does not compile (static assert). The Pico-model times are instruction counts at 250 MHz, 1.5 cycles each; the model under-counts flash stalls and no board has run the game.` }))),
    h('div', { class: 'lbl', style: 'margin:30px 0 8px', text: 'Pico model: median still-draw ms for every setting (click to inspect). The shipped setting is 34.3 ms; the target frame is 33.3 ms.' }), list);

  const x = cv.getContext('2d')!;
  const draw = () => {
    const s = set[idx], W = cv.width, H = cv.height, k = W / 700 + 0.4, R = Math.min(W, H) * 0.45 / FACTS.farBlocks;
    x.clearRect(0, 0, W, H); x.save(); x.translate(W / 2, H / 2);
    const fe = s.meadow.fog_end, md = s.meadow.max_dist;
    if (s.meadow.far_on) { x.fillStyle = 'rgba(98,210,192,.28)'; x.beginPath(); x.arc(0, 0, fe * R, 0, 7); x.fill(); }
    x.fillStyle = 'rgba(255,179,71,.55)'; x.beginPath(); x.arc(0, 0, md * R, 0, 7); x.fill();
    x.strokeStyle = '#b7aa95'; x.setLineDash([6 * k, 5 * k]); x.lineWidth = 1.5; x.beginPath(); x.arc(0, 0, fe * R, 0, 7); x.stroke(); x.setLineDash([]);
    x.fillStyle = '#f3ecdf'; x.beginPath(); x.arc(0, 0, 4 * k, 0, 7); x.fill();
    x.font = `${Math.round(11 * k + 1)}px JetBrains Mono, monospace`; x.fillStyle = '#f3ecdf';
    x.fillText(`real blocks to ${md}`, 8 * k, -md * R * 0.5);
    x.fillStyle = '#b7aa95'; x.fillText(`fog whole at ${fe}`, 8 * k, fe * R * 0.8 + 14 * k);
    if (s.meadow.far_on) { x.fillStyle = '#62d2c0'; x.fillText('far grid', 8 * k, -(md + fe) * R * 0.5); }
    x.restore();
  };
  function row(a: string, b: string, bar?: number, col = 'var(--amber)') { return [h('dt', { text: a }), h('dd', {}, b, bar === undefined ? '' : (() => { const e = h('span', { class: 'dialbar', style: 'display:block' }, h('i', { style: `background:${col};transform:scaleX(${clamp(bar, 0, 1)});transform-origin:0 50%;width:100%` })); return e; })())]; }
  function pick(i: number) {
    idx = clamp(i, 0, set.length - 1); const s: DistSetting = set[idx], m = s.meadow, p = s.pico_still_draw_ms;
    dial.value = String(idx); dial.setAttribute('aria-valuetext', s.label); btn.forEach((b, k) => b.setAttribute('aria-pressed', String(k === idx)));
    name.textContent = s.label; flags.textContent = (GROUP_NAME[s.group] ?? s.group) + (s.flags ? ' · ' + s.flags : ' · the shipped build');
    hostRows.replaceChildren(...row('rays cast', fmtI(m.rays)), ...row('steps taken', fmtI(m.steps), m.steps / maxSteps), ...row('far-grid steps', fmtI(m.far_steps)), ...row('shadow marches', fmtI(m.shadow_marches)));
    picoRows.replaceChildren(...row('median still draw', fmt(p.median) + ' ms', p.median / maxMs, 'var(--teal)'), ...row('95th percentile', fmt(p.p95) + ' ms'), ...row('worst', fmt(p.max) + ' ms'));
    finding.textContent = s.group === 'fog' ? 'Finding: the fog end moves here, but the rays and steps are identical to the shipped build. Fog changes colour, not work, so it saves nothing.' : s.group === 'gov' ? 'The governor drops detail in levels to hold the frame. These are fixed levels; levels 2, 6, 7, 9, 10 and 12 were not built, so they are not shown. Level 0 here is a build with the governor compiled in, so it costs more than the shipped build above.' : '';
    draw();
  }
  dial.addEventListener('input', () => pick(+dial.value));
  fitCanvas(cv, draw); pick(idx);
  return true;
}
