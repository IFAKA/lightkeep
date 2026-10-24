import { reduced } from '../lib/dom';

/**
 * Sound for the game page. Off until the visitor turns it on (never autoplays). One toggle (every [data-sound] button) drives
 * the theme (public/audio/theme.m4a, a 46 s excerpt of the soundtrack's first track, looped) and the six UI sounds the engine's
 * own sfx() renders (public/audio/sfx). Turning it off ducks the theme to nothing over 0.6 s, then pauses it.
 * The state is also written to <html data-audio="on|off"> so a test can read it without listening.
 */
export type Sfx = 'click' | 'select' | 'place' | 'torch' | 'no' | 'success';
const theme = document.getElementById('theme') as HTMLAudioElement;
const pool = new Map<Sfx, HTMLAudioElement>();
const LEVEL = 0.5;
let on = false, fade = 0;

const ramp = (to: number, done?: () => void) => {
  clearInterval(fade);
  const from = theme.volume, n = 12;
  let i = 0;
  fade = window.setInterval(() => {
    i++; theme.volume = Math.min(1, Math.max(0, from + (to - from) * (i / n)));
    if (i >= n) { clearInterval(fade); done?.(); }
  }, 50);
};

const paint = () => {
  document.documentElement.dataset.audio = on ? 'on' : 'off';
  document.querySelectorAll<HTMLElement>('button[data-sound]').forEach((b) => {
    b.setAttribute('aria-pressed', String(on));
    b.setAttribute('aria-label', on ? 'Sound is on. Turn it off' : 'Sound is off. Turn it on');
    b.querySelector('span')!.textContent = on ? 'Sound on' : 'Sound off';
  });
};

/** A UI sound. Silent when sound is off, and under reduced motion. */
export function sfx(n: Sfx) {
  if (!on || reduced()) return;
  let a = pool.get(n);
  if (!a) { a = new Audio(`/audio/sfx/${n}.m4a`); pool.set(n, a); }
  a.volume = 0.7; a.currentTime = 0; void a.play().catch(() => {});
}

export async function setSound(v: boolean) {
  if (v === on) return;
  on = v; paint();
  if (v) {
    theme.volume = 0;
    try { await theme.play(); } catch { on = false; paint(); return; }   // a browser refused: stay off, say so
    ramp(LEVEL);
    (['click', 'select', 'torch', 'no', 'success'] as Sfx[]).forEach((n) => { const a = new Audio(`/audio/sfx/${n}.m4a`); a.preload = 'auto'; pool.set(n, a); });
    sfx('select');
  } else {
    ramp(0, () => { if (!on) theme.pause(); });
  }
}

export function initAudio() {
  theme.volume = 0; paint();
  document.querySelectorAll('button[data-sound]').forEach((b) => b.addEventListener('click', () => void setSound(!on)));
  document.addEventListener('visibilitychange', () => { if (document.hidden) theme.pause(); else if (on) void theme.play().catch(() => {}); });
}
