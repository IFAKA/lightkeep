import { FACTS } from '../config';
import { json, type Budget } from '../lib/data';
import { h, loop, fmt, fmtI, reduced } from '../lib/dom';

/** The hero's picture and words are static HTML (the poster is the LCP). This adds the video after load and a recorded-frame readout. */
export default async function init(root: HTMLElement) {
  const v = root.querySelector<HTMLVideoElement>('#hero-video');
  const saver = (navigator as unknown as { connection?: { saveData?: boolean } }).connection?.saveData;
  if (v && !reduced() && !saver) {
    const start = () => {
      v.muted = true; v.src = v.dataset.src!;
      v.addEventListener('canplay', () => { if (vis) void v.play().catch(() => {}); }, { once: true });
    };
    let vis = true;
    new IntersectionObserver(([e]) => { vis = e.isIntersecting; if (!v.src) return; if (vis) void v.play().catch(() => {}); else v.pause(); }).observe(root);
    if (document.readyState === 'complete') setTimeout(start, 300); else addEventListener('load', () => setTimeout(start, 300), { once: true });
  }

  const b = await json<Budget>('budget.json');
  if (!b || !b.frames.length) return true;
  const copy = root.querySelector('.ro-slot')!;
  const LIM = b.frame_budget_ms || FACTS.frameMs;
  const dd = (id: string, label: string, val: string) => h('div', {}, h('dt', { text: label }), h('dd', { id, text: val }));
  const fill = h('i'); fill.style.background = 'var(--amber)';
  const track = h('div', { class: 'bartrack', 'aria-hidden': 'true' }, fill);
  const ro = h('dl', { class: 'readout', 'aria-label': 'One recorded walk on the Pico 2 model' },
    dd('r-f', 'frame', '0'), dd('r-t', `CPU ms of ${fmt(LIM)}`, '0.0'), dd('r-r', 'RAM budget', fmtI(FACTS.ramBudget) + ' B'), track);
  copy.append(ro, h('p', { class: 'tag', text: 'The numbers come from a separate recorded walk on a model of the Pico 2, replayed here. Not synced to the video, not a live feed, not a real board.' }));
  const q = (id: string) => ro.querySelector<HTMLElement>('#' + id)!;
  let acc = 0, idx = 0;
  const show = () => {
    const f = b.frames[idx % b.frames.length];
    q('r-f').textContent = String(f.frame); q('r-t').textContent = fmt(f.cpu_ms);
    fill.style.width = Math.min(100, (f.cpu_ms / LIM) * 100) + '%'; fill.style.background = f.frame_ms > LIM + 0.1 ? 'var(--red)' : 'var(--amber)';
  };
  show();
  if (reduced()) return true;
  loop(root, (_t, dt) => { acc += dt; if (acc > 90) { acc = 0; idx++; show(); } });
  return true;
}
