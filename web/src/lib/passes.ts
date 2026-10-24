import type { Pix } from './data';
export interface PassDef { id: string; label: string; mode: number; tint: [number, number, number]; what: string; short: string }
// mode: 0 direct, 1 depth ramp, 2 kind palette, 3 gray tinted, 4 shadow tri-state, 5 mask (decoded in the shader)
export const PASSES: PassDef[] = [
  { id: 'final', label: 'Final', mode: 0, tint: [1, 1, 1], what: 'the frame the game drew', short: 'The frame the game drew' },
  { id: 'kind', label: 'Path map', mode: 2, tint: [1, 1, 1], what: 'which path made each pixel: sky, ray march through real blocks, far view, sprite, water', short: 'Which path drew each pixel' },
  { id: 'depth', label: 'Depth', mode: 1, tint: [1, 1, 1], what: 'how far the ray went, in blocks (sky and fog have no hit)', short: 'How far each ray went' },
  { id: 'light', label: 'Light', mode: 3, tint: [1, 0.96, 0.85], what: 'the light level of the face after sun shadow, corner shade and cloud shade (0 to 32); the renderer keeps one level per face, so there is no sun, torch or sky split', short: 'Light level per face' },
  { id: 'shadow', label: 'Sun shadow', mode: 4, tint: [1, 1, 1], what: 'red: the sun march found a shadow; pale: lit; dark: no march was made for this ray', short: 'Where the sun is blocked' },
  { id: 'tile', label: 'Raw tiles', mode: 0, tint: [1, 1, 1], what: 'the 16x16 texture colour at full light, before tint and fog', short: 'Texture before light and fog' },
  { id: 'rays', label: 'Traced rays', mode: 5, tint: [1, 0.7, 0.28], what: 'the pixels whose ray was really traced. The renderer traces a coarse lattice (160 x 120 rays, 2 x 2 pixels each) and fills the cells between', short: 'Pixels with a real ray' },
  { id: 'dirty', label: 'Dirty rects', mode: 5, tint: [0.38, 0.82, 0.75], what: 'the rectangles the game redrew in the step before this frame', short: 'What was redrawn' },
];
export const KIND_NAMES = ['sky', 'real blocks (ray march)', 'far view (height grid)', 'sprite (creature or hand)', 'water'];
export const KIND_COLORS: [number, number, number][] = [[30, 38, 52], [255, 179, 71], [98, 210, 192], [255, 122, 138], [90, 160, 240]];

export function depthBlocks(p: Pix, i: number): number | null {
  const v = p.d[i * 4] * 256 + p.d[i * 4 + 1];
  return v >= 65535 ? null : v / 64;
}
export const gray = (p: Pix, i: number) => p.d[i * 4];
export const rgb = (p: Pix, i: number): [number, number, number] => [p.d[i * 4], p.d[i * 4 + 1], p.d[i * 4 + 2]];
export const hex = (c: number[]) => '#' + c.map((v) => Math.round(v).toString(16).padStart(2, '0')).join('');
