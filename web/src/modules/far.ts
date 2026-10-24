import { FACTS } from '../config';
import { json, type Dist, type DistSetting } from '../lib/data';
import { h, fitCanvas, fmt, fmtI, clamp, more } from '../lib/dom';

const GROUP_ORDER = ['far', 'dist', 'fog', 'gov'];

export default async function init(stage: HTMLElement) {
  const d = await json<Dist>('distance.json');
  if (!d?.settings?.length) return false;
  const set = [...d.settings].sort((a, b) => GROUP_ORDER.indexOf(a.group) - GROUP_ORDER.indexOf(b.group));
  const maxSteps = Math.max(...set.map((s) => s.meadow.steps)), maxMs = Math.max(...set.map((s) => s.pico_still_draw_ms.median));
  let idx = Math.max(0, set.findIndex((s) => s.id === 'far_on_d20'));

  const cv = h('canvas', { class: 'farcv', role: 'img', 'aria-label': 'Top-down schematic of real-block distance, far grid reach and fog end for the chosen setting' });
  const dial = h('input', { type: 'range', min: 0, max: set.length - 1, step: 1, value: idx, 'aria-label': 'Setting' }) as HTMLInputElement;
  const name = h('div', { class: 'far-name', role: 'status', 'aria-live': 'polite' });
  const nums = h('dl', { class: 'bigstats' });
  const hostRows = h('dl', { class: 'insp' }), picoRows = h('dl', { class: 'insp' });
  const list = h('ul', { class: 'covrows', 'aria-label': 'Cost of every setting, Pico model' });
  const btn = set.map((s, i) => { const b = h('button', { type: 'button', text: s.label.replace(/ \(the shipped setting\)/, ''), 'aria-pressed': String(i === idx) }); b.addEventListener('click', () => pick(i)); const t = h('span', { class: 't' }, h('i')); (t.firstChild as HTMLElement).style.transform = `scaleX(${s.pico_still_draw_ms.median / maxMs})`; list.append(h('li', {}, b, t, h('span', { text: fmt(s.pico_still_draw_ms.median) + ' ms' }))); return b; });
  stage.append(h('div', { class: 'far-grid' }, cv,
    h('div', { class: 'dial' }, name, nums, dial)),
    list,
    more(`Real-block distance tops out at ${FACTS.nearBlocks} blocks: a larger value does not compile (static assert).`,
      'The Pico-model times are instruction counts at 250 MHz, 1.5 cycles each, for a still scene. The model under-counts flash stalls and no board has run the game. The shipped setting is 34.3 ms; the target frame is 33.3 ms.',
      'Fog saves nothing: it changes colour, not work. Moving the fog end leaves the rays and steps identical to the shipped build.',
      'The governor drops detail in fixed levels to hold the frame. Levels 2, 6, 7, 9, 10 and 12 were not built, so they are not shown. Level 0 here is a build with the governor compiled in, so it costs more than the shipped build above.',
      `Bytes are the far grid: ${FACTS.farCellBlocks} x ${FACTS.farCellBlocks} blocks per cell, ${FACTS.farGrid} x ${FACTS.farGrid} cells, ${fmtI(FACTS.farGridBytes)} bytes; 0 when the far view is off. Blocks is where the fog is whole.`,
      h('div', {}, h('div', { class: 'lbl', text: `${set.length} real builds, one compile flag each` }), h('div', { class: 'lbl', style: 'margin-top:12px', text: 'Host counters: one frame, meadow camera, seed 4242' }), hostRows,
        h('div', { class: 'lbl', style: 'margin-top:12px', text: 'Pico 2 model: a still scene, a different camera (never compare with the host counters)' }), picoRows)));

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
    name.textContent = s.label.replace(/ \(the shipped setting\)/, '');
    nums.replaceChildren(...[[fmt(m.fog_end, 0), 'blocks'], [fmt(p.median), 'ms on the model'], [fmtI(m.far_on ? FACTS.farGridBytes : 0), 'bytes']].map(([v, l]) => h('div', {}, h('dd', { text: v }), h('dt', { text: l }))));
    hostRows.replaceChildren(...row('flags', s.flags || 'none (the shipped build)'), ...row('rays cast', fmtI(m.rays)), ...row('steps taken', fmtI(m.steps), m.steps / maxSteps), ...row('far-grid steps', fmtI(m.far_steps)), ...row('shadow marches', fmtI(m.shadow_marches)));
    picoRows.replaceChildren(...row('median still draw', fmt(p.median) + ' ms', p.median / maxMs, 'var(--teal)'), ...row('95th percentile', fmt(p.p95) + ' ms'), ...row('worst', fmt(p.max) + ' ms'));
    draw();
  }
  dial.addEventListener('input', () => pick(+dial.value));
  fitCanvas(cv, draw); pick(idx);
  return true;
}
