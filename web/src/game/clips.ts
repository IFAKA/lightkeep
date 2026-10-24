import { reduced } from '../lib/dom';

/**
 * Every <video class="clip">: its file is fetched when it is near the screen, it plays while at least a third of it is
 * visible and pauses when not. A click pauses or plays it. Under reduced motion (or Save-Data) nothing plays by itself:
 * the poster shows and a click starts it.
 */
export function initClips() {
  const vids = [...document.querySelectorAll<HTMLVideoElement>('video.clip')];
  const saver = (navigator as unknown as { connection?: { saveData?: boolean } }).connection?.saveData;
  const auto = !reduced() && !saver;
  const hold = new WeakSet<HTMLVideoElement>();
  const load = (v: HTMLVideoElement) => { if (!v.src && v.dataset.src) { v.src = v.dataset.src; v.preload = 'auto'; } };
  const near = new IntersectionObserver((es) => es.forEach((e) => { if (e.isIntersecting && auto) load(e.target as HTMLVideoElement); }), { rootMargin: '400px 0px' });
  const see = new IntersectionObserver((es) => es.forEach((e) => {
    const v = e.target as HTMLVideoElement;
    if (e.isIntersecting && auto && !hold.has(v)) { load(v); void v.play().catch(() => {}); } else v.pause();
  }), { threshold: 0.35 });
  for (const v of vids) {
    v.muted = true;
    v.addEventListener('playing', () => v.classList.add('on'));
    v.addEventListener('click', () => { load(v); if (v.paused) { hold.delete(v); void v.play().catch(() => {}); } else { hold.add(v); v.pause(); } });
    near.observe(v); see.observe(v);
  }
}
