import { reduced } from '../lib/dom';

/**
 * The last screen's backdrop: the showreel's torchlight chapter, looping (clips/showreel.json says where it is).
 * The still (clips/ending.jpg) is static HTML, so nothing here can hide the notify form: this always returns true.
 */
export default async function init(root: HTMLElement) {
  try {
    const v = root.querySelector<HTMLVideoElement>('.bg video')!;
    const saver = (navigator as unknown as { connection?: { saveData?: boolean } }).connection?.saveData;
    if (reduced() || saver) return true;
    const from = +v.dataset.from!, to = +v.dataset.to!;
    v.muted = true; v.src = v.dataset.src!; v.preload = 'auto';
    v.addEventListener('loadedmetadata', () => { v.currentTime = from; v.classList.add('on'); }, { once: true });
    v.addEventListener('timeupdate', () => { if (v.currentTime >= to || v.currentTime < from - 0.5) v.currentTime = from; });
    new IntersectionObserver(([e]) => { if (e.isIntersecting) void v.play().catch(() => {}); else v.pause(); }, { threshold: 0.3 }).observe(root);
  } catch { /* the still stays */ }
  return true;
}
