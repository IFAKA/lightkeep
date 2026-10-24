import { FACTS, NAME } from '../config';
import { json, dataUrl, type Budget } from '../lib/data';
import { h, loop, fmt, fmtI, reduced } from '../lib/dom';
import { phasesOf, frameTotal } from '../lib/phases';

export default async function init(root: HTMLElement) {
  const b = await json<Budget>('budget.json');
  const ph = b ? phasesOf(b) : [];
  const media = h('div', { class: 'media', 'aria-hidden': 'true' });
  const img = h('img', { src: dataUrl('meadow_day/final.png'), alt: '', width: 320, height: 240, decoding: 'async', fetchpriority: 'high' });
  img.onerror = () => img.remove();
  media.append(img);
  if (!reduced()) {
    const v = h('video', { muted: true, loop: true, playsinline: true, preload: 'metadata', poster: dataUrl('clips/hero.jpg'), 'aria-hidden': 'true' }) as HTMLVideoElement;
    v.muted = true; v.src = dataUrl('clips/hero.mp4');
    v.addEventListener('canplay', () => { img.replaceWith(v); void v.play().catch(() => {}); }, { once: true });
    const io = new IntersectionObserver(([e]) => { if (v.isConnected) e.isIntersecting ? void v.play().catch(() => {}) : v.pause(); });
    io.observe(root);
  }

  root.querySelector('h1')?.remove();
  const copy = h('div', { class: 'copy' },
    h('p', { class: 'kicker', text: `${NAME} · a frame teardown` }),
    (() => { const e = h('h1'); e.innerHTML = '400&nbsp;KB.<br><em>33.3&nbsp;ms.</em><br>One living world.'; return e; })(),
    h('p', { class: 'lede', text: 'How a Raspberry Pi Pico 2 ray-marches every pixel of a 320x240 voxel world, thirty times a second, inside a RAM budget the build enforces. Not released yet.' }),
  );
  root.append(media, copy);
  root.setAttribute('aria-labelledby', 'hero-h'); copy.querySelector('h1')!.id = 'hero-h';
  if (!b || !b.frames.length) return true;

  const dd = (id: string, label: string, v: string) => [h('div', {}, h('dt', { text: label }), h('dd', { id, text: v }))];
  const track = h('div', { class: 'bartrack', 'aria-hidden': 'true' });
  const segs = ph.map((p) => { const i = h('i'); i.style.background = p.color; track.append(i); return i; });
  const ro = h('dl', { class: 'readout', 'aria-label': 'Recorded frame cost' },
    ...dd('r-f', 'frame', '0'), ...dd('r-t', 'ms of 33.3', '0.0'), ...dd('r-r', 'RAM budget', fmtI(FACTS.ramBudget) + ' B'), ...dd('r-s', 'phase', '-'), track);
  copy.append(ro, h('p', { class: 'tag', text: 'Recorded frames from the Arm model, replayed. Not a live feed.' }));
  const q = (id: string) => ro.querySelector<HTMLElement>('#' + id)!;
  let acc = 0, idx = 0;
  const show = () => {
    const f = b.frames[idx % b.frames.length], tot = frameTotal(f, ph);
    q('r-f').textContent = String(idx % b.frames.length); q('r-t').textContent = fmt(tot);
    const top = ph.reduce((a, p) => ((f[p.key] as number) > (f[a.key] as number) ? p : a), ph[0]);
    q('r-s').textContent = top.label;
  };
  segs.forEach((s) => { s.style.flex = '0 0 auto'; });
  const lay = () => {
    const f = b.frames[idx % b.frames.length];
    ph.forEach((p, i) => { segs[i].style.width = ((f[p.key] as number) / FACTS.frameMs) * 100 + '%'; segs[i].style.transform = 'none'; });
  };
  show(); lay();
  if (reduced()) return true;
  loop(root, (_t, dt) => { acc += dt; if (acc > 90) { acc = 0; idx++; show(); lay(); } });
  return true;
}
