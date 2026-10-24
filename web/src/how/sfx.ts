// Tiny UI sounds, off until the visitor turns them on, and remembered only for this visit (a variable, no storage).
// Files: public/audio/sfx/<name>.m4a. A file that is not there is skipped, so the toggle is safe before the sounds exist.
const BASE = import.meta.env.BASE_URL;
export type Sfx = 'pick' | 'right' | 'wrong' | 'flip' | 'next';
const NAMES: Sfx[] = ['pick', 'right', 'wrong', 'flip', 'next'];
let on = false;
const have = new Map<Sfx, string | null>();
let probed: Promise<void> | null = null;

function probe() {
  return (probed ??= Promise.all(NAMES.map(async (n) => {
    const url = `${BASE}audio/sfx/${n}.m4a`;
    try { const r = await fetch(url, { method: 'HEAD' }); have.set(n, r.ok && !(r.headers.get('content-type') ?? '').includes('html') ? url : null); } catch { have.set(n, null); }
  })).then(() => undefined));
}
export const soundOn = () => on;
/** Turns the sound on or off; resolves to how many of the sound files exist (0 means the toggle does nothing yet). */
export async function setSound(v: boolean): Promise<number> {
  on = v; await probe();
  return [...have.values()].filter(Boolean).length;
}
export function play(n: Sfx) {
  if (!on) return;
  const url = have.get(n); if (!url) return;
  const a = new Audio(url); a.volume = 0.5; void a.play().catch(() => undefined);
}
