import type { Budget } from './data';
export interface Phase { key: 'draw' | 'sim' | 'stream'; label: string; color: string; note: string }
// Work by phase from the model's instruction counts (see budget.json notes). They are not additive: drawing is split over both cores and streaming runs on core 1.
export const PHASES: Phase[] = [
  { key: 'draw', label: 'Draw', color: 'var(--title)', note: 'drawing, 1.5 cycles per instruction (hot code in SRAM), at 250 MHz' },
  { key: 'sim', label: 'Update + sound', color: 'var(--info)', note: 'the game update and audio, 4.4 cycles per instruction (code in flash), at 250 MHz' },
  { key: 'stream', label: 'World streaming', color: 'var(--bad)', note: 'making the next row of columns on the second core, 4.4 cycles per instruction, at 250 MHz' },
];
export type Frame = Budget['frames'][number];
