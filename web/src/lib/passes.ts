import type { Pix } from './data';
export interface PassDef { id: string; label: string; mode: number; tint: [number, number, number]; what: string }
// mode: 0 direct, 1 depth ramp, 2 kind palette, 3 gray tinted, 4 shadow tri-state, 5 mask, 6 heat ramp (decoded in the shader and in decode())
export const PASSES: PassDef[] = [
  { id: 'final', label: 'Final', mode: 0, tint: [1, 1, 1], what: 'the frame the game drew' },
  { id: 'kind', label: 'Path map', mode: 2, tint: [1, 1, 1], what: 'which path made each pixel: ray march, far view, sprite, water' },
  { id: 'depth', label: 'Depth', mode: 1, tint: [1, 1, 1], what: 'ray hit distance in blocks' },
  { id: 'light', label: 'Light', mode: 3, tint: [1, 0.96, 0.85], what: 'total light after shading' },
  { id: 'sun', label: 'Sun', mode: 3, tint: [1, 0.72, 0.3], what: 'the sun part of the light' },
  { id: 'torch', label: 'Torch', mode: 3, tint: [1, 0.5, 0.2], what: 'the torch part of the light' },
  { id: 'ambient', label: 'Ambient', mode: 3, tint: [0.38, 0.82, 0.75], what: 'the sky and ambient part of the light' },
  { id: 'shadow', label: 'Sun shadow', mode: 4, tint: [1, 1, 1], what: 'red: the sun march found a shadow; pale: lit; dark: not tested' },
  { id: 'tile', label: 'Raw tiles', mode: 0, tint: [1, 1, 1], what: 'the 16x16 texture colour before lighting and fog' },
  { id: 'dirty', label: 'Dirty rects', mode: 5, tint: [1, 0.7, 0.28], what: 'where this frame differs from the last: what gets redrawn' },
  { id: 'heat', label: 'Heat', mode: 6, tint: [1, 1, 1], what: 'instructions spent here, relative, from the Arm model' },
];
export const KIND_NAMES = ['sky', 'real blocks (ray march)', 'far view (height grid)', 'sprite / entity', 'water'];
export const KIND_COLORS: [number, number, number][] = [[30, 38, 52], [255, 179, 71], [98, 210, 192], [255, 122, 138], [90, 160, 240]];

export function depthBlocks(p: Pix, i: number): number | null {
  const v = p.d[i * 4] * 256 + p.d[i * 4 + 1];
  return v >= 65535 ? null : v / 64;
}
export const gray = (p: Pix, i: number) => p.d[i * 4];
export const rgb = (p: Pix, i: number): [number, number, number] => [p.d[i * 4], p.d[i * 4 + 1], p.d[i * 4 + 2]];
export const hex = (c: number[]) => '#' + c.map((v) => Math.round(v).toString(16).padStart(2, '0')).join('');
