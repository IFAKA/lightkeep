import { dataUrl } from '../lib/data';
import { h, clamp, reduced } from '../lib/dom';

const CLIPS = [
  { id: 'meadow_walk', label: 'Meadow walk', cap: 'Eight seconds of walking through a meadow in the morning sun. Watch the trees throw their shadows.' },
  { id: 'night_torches', label: 'Night, torches', cap: 'Night, with one torch in the player's hand. The light moves with them and shows the ground and the trees.' },
  { id: 'vista_turn', label: 'Far vista', cap: 'From a hilltop, turning slowly. Most of what you see is the coarse far grid, land out to 56 blocks from a 784-byte grid.' },
] as const;
const mmss = (t: number) => `${Math.floor(t / 60)}:${String(Math.floor(t % 60)).padStart(2, '0')}`;

export default async function init(stage: HTMLElement) {
  const v = h('video', { playsinline: true, muted: true, loop: true, preload: 'none', width: 960, height: 720, 'aria-label': 'Recording of the real engine' }) as HTMLVideoElement;
  v.muted = true;
  const view = h('div', { class: 'cl-view' }, v, h('span', { class: 'rec', text: 'recording of the real engine' }));
  const play = h('button', { class: 'btn', type: 'button', 'aria-pressed': 'false', text: 'Play' });
  const sl = h('input', { type: 'range', min: 0, max: 1000, step: 1, value: 0, 'aria-label': 'Scrub the recording' }) as HTMLInputElement;
  const time = h('span', { class: 'time', text: '0:00 / 0:08' });
  const cap = h('p', { class: 'cl-cap', role: 'status', 'aria-live': 'polite' });
  const tabs = h('div', { class: 'seg', role: 'radiogroup', 'aria-label': 'Recording' });
  const tb = CLIPS.map((c, i) => { const b = h('button', { type: 'button', role: 'radio', 'aria-checked': String(i === 0), text: c.label }); b.addEventListener('click', () => pick(i, true)); tabs.append(b); return b; });
  stage.append(h('div', { class: 'clips' }, h('div', { class: 'cl-tabs' }, tabs), view, h('div', { class: 'cl-bar' }, play, sl, time), cap,
    h('p', { class: 'hint' }, h('span', { class: 'kbd', text: 'Space' }), ' play/pause · ', h('span', { class: 'kbd', text: '←' }), ' ', h('span', { class: 'kbd', text: '→' }), ' 1 s · ', h('span', { class: 'kbd', text: '1' }), '-', h('span', { class: 'kbd', text: '3' }), ' switch · 8 seconds each, the frames the game drew, looping.')));
  view.tabIndex = 0; view.setAttribute('role', 'group'); view.setAttribute('aria-label', 'Recording player. Space plays or pauses, arrows step a second, 1 to 3 switch recording.');

  const dur = () => (isFinite(v.duration) && v.duration > 0 ? v.duration : 8);
  const sync = () => { sl.value = String(Math.round((v.currentTime / dur()) * 1000)); time.textContent = `${mmss(v.currentTime)} / ${mmss(dur())}`; };
  const setPlay = () => { const on = !v.paused; play.setAttribute('aria-pressed', String(on)); play.textContent = on ? 'Pause' : 'Play'; };
  function pick(i: number, auto: boolean) {
    const c = CLIPS[i];
    tb.forEach((b, k) => b.setAttribute('aria-checked', String(k === i)));
    v.poster = dataUrl(`clips/${c.id}.jpg`); v.src = dataUrl(`clips/${c.id}.mp4`); cap.textContent = c.cap; sync();
    if (auto && !reduced()) void v.play().catch(() => {}); setPlay();
  }
  const toggle = () => { if (v.paused) void v.play().catch(() => {}); else v.pause(); };
  play.addEventListener('click', toggle); v.addEventListener('click', toggle);
  v.addEventListener('play', setPlay); v.addEventListener('pause', setPlay); v.addEventListener('timeupdate', sync); v.addEventListener('loadedmetadata', sync);
  sl.addEventListener('input', () => { v.currentTime = (+sl.value / 1000) * dur(); sync(); });
  view.addEventListener('keydown', (e) => {
    if (e.key === ' ' || e.key === 'k') { toggle(); e.preventDefault(); }
    else if (e.key === 'ArrowRight') { v.currentTime = clamp(v.currentTime + 1, 0, dur()); e.preventDefault(); }
    else if (e.key === 'ArrowLeft') { v.currentTime = clamp(v.currentTime - 1, 0, dur()); e.preventDefault(); }
    else if (/^[1-3]$/.test(e.key)) { pick(+e.key - 1, true); e.preventDefault(); }
  });
  new IntersectionObserver(([e]) => { if (!e.isIntersecting) v.pause(); }, { threshold: 0.1 }).observe(stage);
  pick(0, false);
  v.preload = 'metadata';
  return true;
}
