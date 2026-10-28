import { FACTS } from '../config';
import { json, type Dist } from '../lib/data';
import { h, fmt, more } from '../lib/dom';

/**
 * The governor's ladder: what each of its 14 levels gives up (PICO.md, "The frame governor") against the time a still frame costs at that level
 * on the Pico 2 model (distance.json, the gov_* settings: fixed levels, one camera, one build each). Levels that were not built have no bar and say so.
 */
const LEVELS: { drops: string }[] = [
  { drops: 'Nothing: the full picture.' },
  { drops: 'Ambient occlusion (the shade in corners).' },
  { drops: 'The water mirror and the column mix.' },
  { drops: 'The blend between neighbouring looks, and cloud shadows.' },
  { drops: 'Water more than 8 blocks away turns opaque.' },
  { drops: 'Flat 4x4 cells at any distance.' },
  { drops: 'Coarse edges on leaves.' },
  { drops: 'Water, leaves and plants drawn flat.' },
  { drops: 'A sun shadow’s edge no longer splits a cell.' },
  { drops: 'Flat wherever four depths are within 1/8.' },
  { drops: 'Flat wherever four depths are within 1/4.' },
  { drops: 'Flat wherever four depths are within 1/2.' },
  { drops: 'One sample per 2x2 pixels, in flat cells.' },
  { drops: 'The same for cells with mixed light too: the coarsest picture there is.' },
];

export default async function init(stage: HTMLElement) {
  const d = await json<Dist>('distance.json');
  const ms = new Map<number, number>();
  for (const s of d?.settings ?? []) { const m = /^gov_l(\d+)$/.exec(s.id); if (m) ms.set(+m[1], s.pico_still_draw_ms.median); }
  if (ms.size < 3) return false;
  const top = Math.max(...ms.values(), FACTS.frameMs) * 1.1;
  let cur = 0;

  const bars = h('div', { class: 'ladder', role: 'list', 'aria-label': 'Cost of a still frame at each governor level' });
  const cells = LEVELS.map((_l, i) => {
    const v = ms.get(i);
    const fillEl = h('i'); if (v !== undefined) { fillEl.style.height = (v / top) * 100 + '%'; fillEl.className = v > FACTS.frameMs ? 'over' : 'ok'; }
    const b = h('button', { class: 'lv', type: 'button', role: 'listitem', 'aria-pressed': 'false', 'aria-label': `Level ${i}${v !== undefined ? `, ${fmt(v)} milliseconds` : ', not measured'}` },
      h('span', { class: 'col' }, fillEl), h('span', { class: 'n', text: String(i) }));
    if (v === undefined) b.classList.add('nm');
    b.addEventListener('click', () => set(i));
    bars.append(b);
    return b;
  });
  const line = h('span', { class: 'budline', style: `bottom:${(FACTS.frameMs / top) * 100}%` }, h('b', { text: `${FACTS.frameMs} ms` }));
  const wrap = h('div', { class: 'ladwrap' }, h('div', { class: 'ladin' }, bars, line));
  const read = h('p', { class: 'cap', role: 'status', 'aria-live': 'polite' });
  const big = h('div', { class: 'bud-top' });
  const val = h('div', { class: 'bigms' }), lbl = h('div', { class: 'lbl' });
  big.append(h('div', {}, lbl, val));
  const sl = h('input', { type: 'range', min: 0, max: LEVELS.length - 1, step: 1, value: 0, 'aria-label': 'Governor level' }) as HTMLInputElement;
  stage.classList.add('gov');
  stage.append(big, wrap, h('div', { class: 'ctl-row' }, h('span', { class: 'lbl', text: 'Level' }), sl), h('div', { class: 'capbox' }, read),
    more('Bars: the median cost of one still frame (a fixed camera) with the governor pinned to that level, on the Pico 2 model: QEMU instruction counts at 250 MHz, 1.5 cycles each. Not the real board, and not a walk.',
      'Levels 2, 6, 7, 9, 10 and 12 were not built as fixed-level binaries, so they have no bar. The levels’ descriptions come from PICO.md.',
      'These bars come from builds with the governor compiled in. The 32.5 ms of the shipped setting in the next chapter is a different build with the governor off, so do not subtract one from the other.',
      'The levels give up the lighting first and the resolution last. What a player sees at the end of the ladder is a flat, blocky picture for a few frames, until the frame is light again.'));

  function set(i: number) {
    cur = i; sl.value = String(i);
    cells.forEach((c, k) => c.setAttribute('aria-pressed', String(k === i)));
    const v = ms.get(i);
    lbl.textContent = `Level ${i}${v === undefined ? ', not measured' : ''}`;
    val.innerHTML = v === undefined ? '<small>no bar</small>' : `${fmt(v)}<small>ms</small>`;
    val.style.color = v === undefined ? 'var(--ghost)' : v > FACTS.frameMs ? 'var(--bad)' : 'var(--good)';
    read.textContent = `Gives up: ${LEVELS[i].drops}`;
  }
  sl.addEventListener('input', () => set(+sl.value));
  set(cur);
  return true;
}
