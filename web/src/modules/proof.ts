import { FACTS } from '../config';
import { json, type Dist } from '../lib/data';
import { h, fmt, more } from '../lib/dom';

/**
 * How we know: three honest boxes (measured, modelled, seen on the board) and the one number that decides it, the shipped still-draw time against the
 * 33.3 ms target, read from distance.json. Nothing here is stronger than the files behind it.
 */
export default async function init(stage: HTMLElement) {
  const d = await json<Dist>('distance.json');
  const on = d?.settings.find((s) => s.id === 'far_on_d20')?.pico_still_draw_ms;
  const box = (cls: string, title: string, items: string[]) => h('div', { class: `lim ${cls}` }, h('h3', { text: title }), h('ul', {}, ...items.map((t) => h('li', { text: t }))));
  const cols = h('div', { class: 'limits three' },
    box('yes', 'Measured', [
      'Every picture and clip: the engine’s own, drawn on a Mac.',
      'Counts: rays, steps, sun marches, redrawn pixels.',
      'The dirty-rectangle check over 3,000 frames.',
      'The RAM total, counted by every build.']),
    box('mid', 'Modelled', [
      'Every time on the Pico 2: counted instructions turned into milliseconds.',
      'The chip’s speed: 250 MHz (stock is 150).',
      'Cache stalls: flash code is guessed at 4.4 cycles an instruction.']),
    box('no', 'On the real board', [
      'The full game runs on a real Pico 2.',
      'Over a whole night, 99 of 100 frames took 32.9 ms or less.',
      'That is with detail at its lowest level.']));
  const wrap = h('div', { class: 'stage-in' });
  if (on) {
    const top = Math.max(on.p95, FACTS.frameMs) * 1.12, pc = (v: number) => (v / top) * 100 + '%';
    wrap.append(h('div', { class: 'gauge', role: 'img', 'aria-label': `One still frame, shipped setting: median ${fmt(on.median)} milliseconds, 95th percentile ${fmt(on.p95)}, target ${FACTS.frameMs}.` },
      h('i', { class: 'track' }), h('i', { class: 'med', style: `width:${pc(on.median)}` }), h('i', { class: 'p95', style: `left:${pc(on.median)};width:calc(${pc(on.p95)} - ${pc(on.median)})` }),
      h('b', { class: 'tgt', style: `left:${pc(FACTS.frameMs)}` }, h('span', { text: `target ${FACTS.frameMs}` })),
      h('span', { class: 'mk m1', style: `left:${pc(on.median)}`, text: `median ${fmt(on.median)}` }),
      h('span', { class: 'mk m2', style: `left:${pc(on.p95)}`, text: `p95 ${fmt(on.p95)}` })));
  }
  stage.classList.add('proof');
  stage.append(cols, wrap,
    more('The gauge is the shipped setting’s still-frame draw on the Pico 2 model, in milliseconds. It is over the target on the worst frames, in the model.',
      'The model: QEMU Cortex-M33 instruction counts, with drawing at 1.5 cycles an instruction (code that lives in fast RAM) and the rest at 4.4 (code in flash). PICO.md says the model likely under-counts flash stalls.',
      'The 250 MHz is an overclock; the reference build in SPEC.md is a stock 150 MHz Pico 2. Nothing on this page was measured at 150.',
      'The frame governor is what is meant to close the gap on a heavy frame by lowering detail. It is in the board firmware and ran in the night test on the real board.'));
  return true;
}
