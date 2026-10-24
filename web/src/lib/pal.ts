// Canvas colours, read from the CSS variables in style.css (which mirror the game's kit.c palette), so a canvas never
// carries a hex of its own. Read lazily, after the stylesheet is in.
import { css } from './dom';

const names = ['text', 'muted', 'title', 'good', 'bad', 'info', 'dim', 'ghost', 'shout', 'panel', 'edge', 'sel', 'dark', 'stage'] as const;
type Name = (typeof names)[number];
let cache: Record<Name, string> | null = null;

/** The game's colour roles as CSS colour strings. */
export function pal(): Record<Name, string> {
  if (!cache) { cache = {} as Record<Name, string>; for (const n of names) cache[n] = css('--' + n) || '#ff00ff'; }
  return cache;
}
/** "#rrggbb" to [r, g, b]. */
export const rgbOf = (hex: string): [number, number, number] => { const n = parseInt(hex.slice(1), 16); return [(n >> 16) & 255, (n >> 8) & 255, n & 255]; };
/** The pixel font for canvas text; resolves once the font is usable so the first draw is not in a fallback. */
export const PIXEL = '"LK Pixel", ui-monospace, monospace';
export const fontReady = (px = 16) => document.fonts.load(`${px}px "LK Pixel"`).catch(() => []);
