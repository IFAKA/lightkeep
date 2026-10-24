import type { Budget } from './data';
export const PHASE_COLORS = ['#62d2c0', '#ff7a8a', '#ffb347', '#a6d86e', '#d9c9a3'];
export interface Phase { key: string; label: string; color: string }
export const BASE_PHASES: Phase[] = [
  { key: 'sim', label: 'Update', color: PHASE_COLORS[0] },
  { key: 'stream', label: 'World streaming', color: PHASE_COLORS[1] },
  { key: 'draw', label: 'Draw', color: PHASE_COLORS[2] },
];
/** Phases present in the data: the three known ones, then any other numeric key (audio, present, ...). */
export function phasesOf(b: Budget): Phase[] {
  const skip = new Set(['frame', 'gov_level', 'over', 't']);
  const out = BASE_PHASES.filter((p) => b.frames.some((f) => typeof f[p.key] === 'number'));
  const extra = new Set<string>();
  for (const f of b.frames.slice(0, 50)) for (const [k, v] of Object.entries(f)) if (typeof v === 'number' && !skip.has(k) && !out.some((p) => p.key === k)) extra.add(k);
  [...extra].forEach((k, i) => out.push({ key: k, label: k[0].toUpperCase() + k.slice(1), color: PHASE_COLORS[3 + (i % 2)] }));
  return out;
}
export const frameTotal = (f: Budget['frames'][number], ph: Phase[]) => ph.reduce((a, p) => a + (typeof f[p.key] === 'number' ? (f[p.key] as number) : 0), 0);
