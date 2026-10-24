// Data loading. The site ships only what is in /data (see DATA.md). A missing file returns null; modules hide themselves.
const BASE = import.meta.env.BASE_URL;
export const dataUrl = (p: string) => `${BASE}data/${p}`;
const cache = new Map<string, Promise<unknown>>();

export function markPlaceholder(v: unknown) {
  if (v && typeof v === 'object' && (v as { placeholder?: unknown }).placeholder === true) {
    document.getElementById('ph')?.removeAttribute('hidden');
  }
}

export function json<T>(path: string): Promise<T | null> {
  let p = cache.get(path) as Promise<T | null> | undefined;
  if (!p) {
    p = fetch(dataUrl(path))
      .then((r) => (r.ok ? r.json() : null))
      .catch(() => null)
      .then((v) => { markPlaceholder(v); return v as T | null; });
    cache.set(path, p);
  }
  return p;
}

export interface Pix { w: number; h: number; d: Uint8ClampedArray }
const pixCache = new Map<string, Promise<Pix | null>>();
/** Decodes a PNG to exact RGBA bytes (no colour management, no premultiply). */
export function pix(path: string): Promise<Pix | null> {
  let p = pixCache.get(path);
  if (!p) {
    p = fetch(dataUrl(path))
      .then((r) => (r.ok ? r.blob() : Promise.reject()))
      .then((b) => createImageBitmap(b, { colorSpaceConversion: 'none', premultiplyAlpha: 'none' }))
      .then((bm) => {
        const c = document.createElement('canvas'); c.width = bm.width; c.height = bm.height;
        const x = c.getContext('2d', { willReadFrequently: true })!; x.drawImage(bm, 0, 0);
        const id = x.getImageData(0, 0, bm.width, bm.height);
        return { w: bm.width, h: bm.height, d: id.data } as Pix;
      })
      .catch(() => null);
    pixCache.set(path, p);
  }
  return p;
}

export function toCanvas(p: Pix, into?: HTMLCanvasElement): HTMLCanvasElement {
  const c = into ?? document.createElement('canvas'); c.width = p.w; c.height = p.h;
  c.getContext('2d')!.putImageData(new ImageData(new Uint8ClampedArray(p.d), p.w, p.h), 0, 0);
  return c;
}

export interface Meta {
  placeholder?: boolean; scene: string; seed: number; time_of_day: string; player: unknown; frame: number; render_ms_pico_model: number;
  counts: { rays: number; steps: number; far_rays: number; shadow_marches: number }; passes: string[]; notes?: string;
}
export interface Budget {
  placeholder?: boolean; budget_ms?: number; scene?: string;
  frames: { sim: number; stream: number; draw: number; [k: string]: number | boolean }[];
  functions: { name: string; cycles: number; share: number; group?: string }[];
  ram?: { total: number; regions: { name: string; bytes: number }[] };
}
export interface World { placeholder?: boolean; seed: number; chunk: number; fog_start?: number; fog_end?: number; ticks: { t: number; player: [number, number]; made: [number, number][] }[] }
export interface Dist { placeholder?: boolean; near_blocks?: number; far_blocks?: number; settings: { view_blocks: number; frame_ms: number; far_share: number }[] }
export interface Textures { placeholder?: boolean; tiles: { name: string; size: number; steps: { label?: string; rgb: number[] }[] }[] }

export const meta = (s: string) => json<Meta>(`${s}/meta.json`);
