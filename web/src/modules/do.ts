import { h, more, fit } from '../lib/dom';
import { dataUrl } from '../lib/data';

/**
 * What you do, in four real frames: no words to read beyond a verb on each. The sentence under the heading says the same in plain words.
 * Every verb is in DESIGN.md (towns and lights, hunters that come for your food, caves with their own life, fishing).
 */
const TILES = [
  { scene: 'meadow_day', verb: 'Build', alt: 'A meadow by day' },
  { scene: 'forest_dusk', verb: 'Defend', alt: 'A forest at dusk' },
  { scene: 'cave_torch', verb: 'Dig', alt: 'A cave lit by a torch' },
  { scene: 'shore_night', verb: 'Fish', alt: 'A shore at night' },
];

export default async function init(stage: HTMLElement) {
  const grid = h('div', { class: 'quad' }, ...TILES.map((t) => {
    const img = h('img', { class: 'px', src: dataUrl(`${t.scene}/final.png`), width: 320, height: 240, alt: t.alt, decoding: 'async' });
    return h('figure', {}, img, h('figcaption', { class: 'tag b', text: t.verb }));
  }));
  const bad = new Promise<boolean>((res) => { let n = 0; grid.querySelectorAll('img').forEach((i) => i.addEventListener('error', () => { if (++n === TILES.length) res(true); }, { once: true })); setTimeout(() => res(false), 4000); });
  if (await bad) return false;
  stage.append(fit(4 / 3, grid).vis,
    more('Four frames from the real engine, each a different place and hour. Nothing here is a mock-up.',
      'Build: set lights and found towns. Defend: at night, hunters come for the food you store. Dig: caves have their own life, set by the land above. Fish: from the water, with a rod.',
      'By design there are no timers and nothing decays while you are away. This is the game on paper: nobody has played it for long yet.'));
  return true;
}
