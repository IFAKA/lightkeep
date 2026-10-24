// Data loading. The site ships only what is in /data (see DATA.md). A missing file returns null; modules hide themselves.
const BASE = import.meta.env.BASE_URL;
export const dataUrl = (p: string) => `${BASE}data/${p}`;
const cache = new Map<string, Promise<unknown>>();

export function json<T>(path: string): Promise<T | null> {
  let p = cache.get(path) as Promise<T | null> | undefined;
  if (!p) {
    p = fetch(dataUrl(path))
      .then((r) => (r.ok ? r.json() : null))
      .catch(() => null)
      .then((v) => v as T | null);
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
  scene: string; seed: number; frame: number; passes: string[]; notes?: string; dirty_event?: string;
  time_of_day: { hour: number; tod_frames: number; day_len_frames: number };
  player: { x: number; y: number; z: number; yaw: number; pitch: number };
  counts: {
    rays: number; ray_grid: [number, number]; steps: number; far_rays: number; far_steps: number; shadow_marches: number; shadowed_rays: number;
    pixels_by_kind: Record<string, number>; dirty_pixels: number; dirty_frames_of_300: { none: number; partial: number; whole_view: number };
  };
}
export interface Budget {
  scene: string; frame_budget_ms: number; notes?: string;
  frames: { frame: number; sim: number; stream: number; draw: number; cpu_ms: number; frame_ms: number; dirty_rects: number; insns: { update: number; audio: number; draw: number; job: number } }[];
  functions: { name: string; cycles: number; share: number; group?: string }[];
}
export interface World {
  seed: number; mode: string; ticks: number; tick_hz: number; notes: string; encoding: string;
  constants: { WIN: number; WH: number; FAR_C: number; FAR_S: number; LK_MAX_DIST: number; FAR_PER_FRAME: number; FAR_JOB_MAX: number; far_reach_blocks: number };
  d_player_x100: number[]; d_player_z100: number[]; d_window_ox: number[]; d_window_oz: number[];
  cut_xlo: number[]; cut_xhi: number[]; cut_zlo: number[]; cut_zhi: number[];
  d_yaw_mrad: number[]; half_width_tan_x1000: number[];
  d_far_cx0: number[]; d_far_cz0: number[]; far_empty: number[]; fog_end: number[]; governor_far: number[];
  window_percent_made: number[]; arriving: number[]; row_in_progress: number[];
}
export interface SceneCounts { scene: string; rays: number; real_block_rays: number; steps: number; far_rays: number; far_steps: number; shadow_marches: number; shadowed_rays: number; fog_end: number; max_dist: number; win: number; far_on: number; gov_level: number }
export interface DistSetting { id: string; label: string; group: string; flags: string; meadow: SceneCounts; vista: SceneCounts; pico_still_draw_ms: { min: number; median: number; p95: number; max: number } }
export interface Dist { settings: DistSetting[]; notes: string[] }
export interface Textures {
  tile_size: number; encoding: string; notes: string;
  tiles: { name: string; block: number; unit: string; process: string; steps: { step: number; label?: string; rgb: number[] }[]; size?: number; final: number[] }[];
}

export const meta = (s: string) => json<Meta>(`${s}/meta.json`);
