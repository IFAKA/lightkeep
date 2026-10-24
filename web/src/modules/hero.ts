import { dataUrl, json } from '../lib/data';
import { h, loop, reduced, hasFile } from '../lib/dom';

interface Showreel { duration: number; chapters: { id: string; label: string; start: number; end: number }[] }

/**
 * The hero's poster and words are static HTML (the poster is the LCP). After load this adds the showreel video and its
 * chapter chips (from clips/showreel.json). A missing showreel falls back to the meadow clip, with no chips.
 */
export default async function init(root: HTMLElement) {
  const v = root.querySelector<HTMLVideoElement>('#hero-video')!;
  const poster = root.querySelector<HTMLImageElement>('#hero-poster')!;
  const chapEl = root.querySelector<HTMLElement>('#chapters')!;
  const saver = (navigator as unknown as { connection?: { saveData?: boolean } }).connection?.saveData;
  v.muted = true;

  // poster missing (showreel not produced yet): use the meadow frame
  const fixPoster = () => { if (poster.complete && poster.naturalWidth === 0) poster.src = poster.src.replace('showreel', 'meadow_walk'); };
  poster.addEventListener('error', () => { if (!poster.src.includes('meadow_walk')) poster.src = dataUrl('clips/meadow_walk.jpg'); }, { once: true });
  fixPoster();

  let ready: Promise<void> | null = null;
  const load = () => (ready ??= (async () => {
    const main = v.dataset.src!;
    v.src = (await hasFile(main, 'video')) ? main : v.dataset.fallback!;
    await new Promise<void>((res) => { v.addEventListener('loadedmetadata', () => res(), { once: true }); v.addEventListener('error', () => res(), { once: true }); v.preload = 'auto'; v.load(); });
    v.classList.add('on'); // the video fades over the poster
  })());

  let vis = true, userPaused = false;
  const sync = () => { if (!ready) return; if (vis && !userPaused && !reduced()) void v.play().catch(() => {}); else v.pause(); };
  new IntersectionObserver(([e]) => { vis = e.isIntersecting; sync(); }).observe(root);
  const start = () => { void load().then(sync); };
  if (!reduced() && !saver) { if (document.readyState === 'complete') setTimeout(start, 300); else addEventListener('load', () => setTimeout(start, 300), { once: true }); }

  // chapters
  const sr = await json<Showreel>('clips/showreel.json');
  if (!sr?.chapters?.length || !(await hasFile(v.dataset.src!, 'video'))) return true;
  const dur = sr.duration;
  const chips = sr.chapters.map((c) => {
    const fill = h('i', { 'aria-hidden': 'true' });
    const b = h('button', { type: 'button', class: 'chap', 'aria-pressed': 'false', title: `Jump to ${c.label}` }, fill, h('span', { text: c.label }));
    b.addEventListener('click', async () => {
      await load();
      userPaused = false; v.currentTime = c.start;
      if (reduced()) v.pause(); else void v.play().catch(() => {});
    });
    chapEl.append(b);
    return { c, b, fill };
  });
  const pp = h('button', { type: 'button', class: 'chap pp', 'aria-label': 'Pause the recording', title: 'Pause or play', text: 'Pause' });
  pp.addEventListener('click', async () => { await load(); if (v.paused) { userPaused = false; void v.play().catch(() => {}); } else { userPaused = true; v.pause(); } });
  const setPP = () => { const on = !v.paused; pp.textContent = on ? 'Pause' : 'Play'; pp.setAttribute('aria-label', on ? 'Pause the recording' : 'Play the recording'); };
  v.addEventListener('play', setPP); v.addEventListener('pause', setPP); setPP();
  chapEl.append(pp); chapEl.hidden = false;

  let active = -1;
  const follow = () => {
    const t = v.currentTime; let k = sr.chapters.findIndex((c) => t >= c.start && t < c.end); if (k < 0) k = t >= (sr.chapters.at(-1)?.start ?? dur) ? sr.chapters.length - 1 : 0;
    if (k !== active) { active = k; chips.forEach((x, i) => x.b.setAttribute('aria-pressed', String(i === k))); }
    const c = sr.chapters[k]; chips[k].fill.style.transform = `scaleX(${Math.min(1, Math.max(0, (t - c.start) / Math.max(0.01, c.end - c.start)))})`;
    chips.forEach((x, i) => { if (i !== k) x.fill.style.transform = 'scaleX(0)'; });
  };
  follow();
  v.addEventListener('seeked', follow);
  loop(root, () => { if (!v.paused) follow(); });
  return true;
}
