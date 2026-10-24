import './style.css';
import './game.css';
import { initAudio, sfx, setSound } from './game/audio';
import { initClips } from './game/clips';

/**
 * The game page's own behaviour (main.ts still builds the nav, scroll motion and the closing backdrop):
 * the sound toggle and UI sounds, the clip players, the tabs that share a narrow screen, the live section (dial and scene chips),
 * the walk map, and the notify form's check.
 */
initAudio(); initClips();
void setSound; // exported for tests and for the console: setSound(true)

// UI sounds: one delegate. Buttons say "click", chips and scene chips say "select". Silent while sound is off.
document.addEventListener('click', (e) => {
  const t = (e.target as HTMLElement).closest<HTMLElement>('a,button');
  if (!t || t.matches('[data-sound]') || t.closest('#live-chaps')) return;
  if (t.matches('.cta,.notify,.slot,.foot button')) sfx('click'); else if (t.matches('.chip')) sfx('select');
});

// tabs: on a narrow screen two clips share the room, one at a time
document.querySelectorAll<HTMLElement>('.gs[data-tab]').forEach((sec) => {
  sec.querySelectorAll<HTMLButtonElement>('.tabs [data-t]').forEach((b) => b.addEventListener('click', () => {
    sec.dataset.tab = b.dataset.t;
    sec.querySelectorAll('.tabs [data-t]').forEach((o) => o.setAttribute('aria-pressed', String(o === b)));
  }));
});

// notify: a typed address that is not an address says "no" and stays; a good one says "success" and opens the mail app (main.ts)
document.addEventListener('submit', (e) => {
  const f = e.target as HTMLFormElement; if (f.id !== 'notify-form') return;
  const i = document.getElementById('notify-email') as HTMLInputElement, v = i.value.trim();
  if (v && !/^[^\s@]+@[^\s@]+\.[^\s@]+$/.test(v)) { e.preventDefault(); e.stopImmediatePropagation(); i.setAttribute('aria-invalid', 'true'); i.focus(); sfx('no'); return; }
  i.removeAttribute('aria-invalid'); sfx('success');
}, true);

void import('./game/live').then((m) => m.default());
void import('./game/map').then((m) => m.default());
