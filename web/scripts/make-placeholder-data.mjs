// Generates CLEARLY PLACEHOLDER data in the exact contract of DATA.md (every meta/budget has "placeholder": true).
// Usage: node scripts/make-placeholder-data.mjs [--force]   (refuses to overwrite real data unless --force)
import { deflateSync } from 'node:zlib';
import { mkdirSync, writeFileSync, existsSync, readFileSync, readdirSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';

const root = join(dirname(fileURLToPath(import.meta.url)), '..', 'public', 'data');
const force = process.argv.includes('--force');
if (existsSync(join(root, 'budget.json')) && !force) {
  const b = JSON.parse(readFileSync(join(root, 'budget.json'), 'utf8'));
  if (!b.placeholder) { console.error('public/data holds REAL data; use --force to overwrite'); process.exit(1); }
}
const W = 320, H = 240;

// ---- tiny PNG encoder (8-bit gray=0 or RGB=2) ----
const crcT = new Uint32Array(256).map((_, n) => { let c = n; for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1; return c >>> 0; });
const crc = (b) => { let c = ~0; for (const x of b) c = crcT[(c ^ x) & 255] ^ (c >>> 8); return ~c >>> 0; };
const chunk = (t, d) => { const o = Buffer.alloc(12 + d.length); o.writeUInt32BE(d.length, 0); o.write(t, 4, 'latin1'); d.copy(o, 8); o.writeUInt32BE(crc(o.subarray(4, 8 + d.length)), 8 + d.length); return o; };
function png(px, ch) { // px: Uint8Array W*H*ch
  const raw = Buffer.alloc((W * ch + 1) * H);
  for (let y = 0; y < H; y++) { raw[y * (W * ch + 1)] = 0; Buffer.from(px.buffer, px.byteOffset + y * W * ch, W * ch).copy(raw, y * (W * ch + 1) + 1); }
  const ihdr = Buffer.alloc(13); ihdr.writeUInt32BE(W, 0); ihdr.writeUInt32BE(H, 4); ihdr[8] = 8; ihdr[9] = ch === 1 ? 0 : 2;
  return Buffer.concat([Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]), chunk('IHDR', ihdr), chunk('IDAT', deflateSync(raw, { level: 9 })), chunk('IEND', Buffer.alloc(0))]);
}
const save = (p, buf) => { mkdirSync(dirname(p), { recursive: true }); writeFileSync(p, buf); };
let seedv = 1; const rnd = () => ((seedv = (seedv * 1664525 + 1013904223) >>> 0) / 4294967296);
const hash = (x, y, s) => { let h = (x * 374761393 + y * 668265263 + s * 2147483647) >>> 0; h = ((h ^ (h >>> 13)) * 1274126177) >>> 0; return ((h ^ (h >>> 16)) >>> 0) / 4294967296; };

const SCENES = {
  meadow_day: { time: 'day', sky: [150, 200, 240], grass: [90, 160, 70], sun: 1, torch: 0, amb: .35, water: false, horizon: 110 },
  forest_dusk: { time: 'dusk', sky: [230, 150, 110], grass: [50, 100, 60], sun: .5, torch: 0, amb: .3, water: false, horizon: 100 },
  cave_torch: { time: 'night', sky: [10, 12, 20], grass: [110, 100, 95], sun: 0, torch: 1, amb: .06, water: false, horizon: 118, cave: true },
  shore_night: { time: 'night', sky: [12, 20, 50], grass: [190, 175, 130], sun: 0, torch: .45, amb: .15, water: true, horizon: 108 },
  vista: { time: 'day', sky: [150, 200, 240], grass: [120, 150, 80], sun: 1, torch: 0, amb: .4, water: false, horizon: 96, vista: true },
};

function scene(name, S, idx) {
  seedv = 100 + idx;
  const N = W * H;
  const depth = new Uint8Array(N * 3), kind = new Uint8Array(N), light = new Uint8Array(N), sun = new Uint8Array(N), torch = new Uint8Array(N),
    amb = new Uint8Array(N), shadow = new Uint8Array(N), tile = new Uint8Array(N * 3), dirty = new Uint8Array(N), heat = new Uint8Array(N), fin = new Uint8Array(N * 3);
  const hz = S.horizon;
  let rays = 0, steps = 0, far = 0, sm = 0;
  for (let y = 0; y < H; y++) for (let x = 0; x < W; x++) {
    const i = y * W + x;
    let d = 65535 / 64, k = 0;
    if (y > hz) { d = Math.min(400, (S.vista ? 90 : 70) / (y - hz + .5)); k = d < 20 ? 1 : 2; if (S.cave) { d = Math.min(d, 8 + 4 * Math.sin(x / 30)); k = 1; } }
    // a few "tree" columns and a sprite
    const tcol = Math.floor(x / 34); const th = 40 + hash(tcol, 1, idx) * 60;
    if (y > hz - th && y <= hz && hash(tcol, 2, idx) > .45 && (x % 34) > 12 && (x % 34) < 22 && !S.vista) { d = 6 + hash(tcol, 3, idx) * 8; k = 1; }
    if (S.water && y > hz + 30 && x < 200) { k = 4; }
    if (Math.hypot(x - 170, y - 160) < 14) { d = 4; k = 3; }
    kind[i] = k;
    const dv = k === 0 ? 65535 : Math.round(d * 64);
    depth[i * 3] = dv >> 8; depth[i * 3 + 1] = dv & 255; depth[i * 3 + 2] = 0;
    // tile colour: 16 px tiles of the ground colour with hashed variation
    const tx = (x >> 4), ty = (y >> 4); const v = .8 + .35 * hash(tx + (x & 15 >> 2), ty + (y & 15 >> 2), idx);
    let tc = k === 0 ? S.sky : k === 4 ? [40, 90, 160] : k === 3 ? [220, 170, 90] : (y <= hz ? [100, 70, 45] : S.grass);
    for (let c = 0; c < 3; c++) tile[i * 3 + c] = Math.min(255, tc[c] * (k === 0 ? 1 : v));
    // light parts
    let sh = 128;
    if (k === 1 || k === 2) { sh = hash(x >> 3, y >> 3, idx + 7) > .78 && S.sun > 0 ? 255 : (S.sun > 0 ? 0 : 128); }
    shadow[i] = sh;
    const sunL = k === 0 ? 0 : S.sun * 200 * (sh === 255 ? 150 / 256 : 1) * (k === 2 ? .8 : 1);
    const tL = S.torch * Math.max(0, 255 * (1 - Math.hypot(x - 160, y - 190) / 150)) * (k === 0 ? 0 : 1);
    const aL = (k === 0 ? 255 : S.amb * 255);
    sun[i] = sunL; torch[i] = tL; amb[i] = aL;
    const L = Math.min(255, sunL + tL + aL * .6); light[i] = L;
    const fog = k === 0 ? 0 : Math.min(1, Math.max(0, (d - 12) / 44));
    for (let c = 0; c < 3; c++) fin[i * 3 + c] = tile[i * 3 + c] * (k === 0 ? 1 : L / 255) * (1 - fog) + S.sky[c] * fog * (S.sun || .5) * .9;
    // heat: bands by rect (8x8)
    heat[i] = Math.min(255, 40 + (k === 1 ? 140 : k === 2 ? 70 : 20) * (.6 + .4 * hash(x >> 3, y >> 3, 9)) + (sh === 255 ? 40 : 0));
    if (k === 1 || k === 4) rays++; if (k === 2) far++; if (k) steps += Math.round(20 / Math.max(1, d / 6)); if (sh !== 128) sm++;
  }
  // dirty rects: a handful of 16-48 px rects
  for (let n = 0; n < 9; n++) { const rw = 16 + Math.floor(rnd() * 40), rh = 16 + Math.floor(rnd() * 30), rx = Math.floor(rnd() * (W - rw)), ry = 60 + Math.floor(rnd() * (H - 60 - rh)); for (let y = ry; y < ry + rh; y++) for (let x = rx; x < rx + rw; x++) dirty[y * W + x] = 255; }
  // placeholder watermark stripes on final (also marks it as fake)
  for (let y = 0; y < H; y++) for (let x = 0; x < W; x++) if (((x + y) >> 4) % 9 === 0) { const i = (y * W + x) * 3; fin[i] = fin[i] * .5 + 120; }
  const dir = join(root, name);
  save(join(dir, 'final.png'), png(fin, 3)); save(join(dir, 'depth.png'), png(depth, 3)); save(join(dir, 'kind.png'), png(kind, 1));
  save(join(dir, 'light.png'), png(light, 1)); save(join(dir, 'sun.png'), png(sun, 1)); save(join(dir, 'torch.png'), png(torch, 1)); save(join(dir, 'ambient.png'), png(amb, 1));
  save(join(dir, 'shadow.png'), png(shadow, 1)); save(join(dir, 'tile.png'), png(tile, 3)); save(join(dir, 'dirty.png'), png(dirty, 1)); save(join(dir, 'heat.png'), png(heat, 1));
  save(join(dir, 'meta.json'), JSON.stringify({
    placeholder: true, scene: name, seed: 1000 + idx, time_of_day: S.time, player: { x: 12.5 + idx, y: 34, z: -8.25 }, frame: 600 + idx * 50,
    render_ms_pico_model: +(14 + idx * 2.7).toFixed(1), counts: { rays, steps, far_rays: far, shadow_marches: sm },
    passes: ['final', 'kind', 'depth', 'light', 'sun', 'torch', 'ambient', 'shadow', 'tile', 'dirty', 'heat'], notes: 'PLACEHOLDER synthetic frame, not from the engine.',
  }, null, 1));
}
Object.entries(SCENES).forEach(([n, s], i) => scene(n, s, i));

// ---- budget.json ----
seedv = 7;
const frames = [];
for (let f = 0; f < 240; f++) {
  const spike = f % 61 === 40 ? 9 : 0, walk = 1 + .5 * Math.sin(f / 18);
  const sim = +(3.1 + walk * .9 + rnd() * .5).toFixed(2), stream = +(spike ? 4.5 + rnd() * 2 : .6 + rnd() * .8).toFixed(2), draw = +(15 + walk * 4 + rnd() * 2 + spike).toFixed(2);
  frames.push({ frame: f, sim, stream, draw, audio: +(.9 + rnd() * .2).toFixed(2), gov_level: spike ? 11 : f % 90 > 60 ? 4 : 0, over: sim + stream + draw + 1 > 33.3 });
}
const fnames = [['march_near', 'ray march', 26], ['shade', 'light', 14], ['far_trace', 'ray march', 11], ['sun_march', 'light', 3.3], ['tex_fetch', 'texture', 9], ['fog_blend', 'light', 6], ['sprites', 'entities', 5], ['mobs_update', 'sim', 6], ['world_stream', 'stream', 5], ['dirty_rects', 'present', 4], ['spi_blit', 'present', 5], ['audio_mix', 'audio', 3], ['other', 'misc', 2.7]];
const budget = {
  placeholder: true, budget_ms: 33.3, clock_mhz: 250, scene: 'placeholder',
  frames,
  functions: fnames.map(([name, group, share]) => ({ name, group, cycles: Math.round(share * 1.2e6), share: +(share / 100).toFixed(4) })),
  ram: { total: 409600, regions: [['world window', 180000], ['render buffers', 76800], ['textures', 40960], ['far height grid', 784], ['sun map', 5832], ['audio', 24000], ['mobs and items', 30000], ['stacks and misc', 30000], ['free', 21224]].map(([name, bytes]) => ({ name, bytes })) },
};
const used = budget.ram.regions.reduce((a, r) => a + r.bytes, 0); budget.ram.regions[budget.ram.regions.length - 1].bytes += 409600 - used;
save(join(root, 'budget.json'), JSON.stringify(budget));

// ---- world.json ----
const ticks = []; const made = new Set(); let px = 0, pz = 0;
for (let t = 0; t < 160; t++) {
  px = t * .6; pz = 12 * Math.sin(t / 22);
  const pcx = Math.floor(px / 16), pcz = Math.floor(pz / 16), ring = Math.min(5, 1 + Math.floor(t / 8));
  for (let dx = -ring; dx <= ring; dx++) for (let dz = -ring; dz <= ring; dz++) if (Math.hypot(dx, dz) <= ring + .3) made.add(`${pcx + dx},${pcz + dz}`);
  for (const k of [...made]) { const [cx, cz] = k.split(',').map(Number); if (Math.hypot(cx - pcx, cz - pcz) > 7) made.delete(k); }
  ticks.push({ t, player: [+px.toFixed(2), +pz.toFixed(2)], made: [...made].map((k) => k.split(',').map(Number)) });
}
save(join(root, 'world.json'), JSON.stringify({ placeholder: true, seed: 1234, chunk: 16, fog_start: 20, fog_end: 56, ticks }));

// ---- distance.json ----
save(join(root, 'distance.json'), JSON.stringify({ placeholder: true, near_blocks: 20, far_blocks: 56, settings: [[12, 12.1, 0.0], [20, 17.4, 0.0], [32, 20.2, 0.18], [44, 22.9, 0.31], [56, 25.6, 0.42]].map(([view_blocks, frame_ms, far_share]) => ({ view_blocks, frame_ms, far_share })) }));

// ---- textures.json ----
const tiles = [['grass', [90, 160, 70]], ['stone', [130, 130, 135]], ['wood', [140, 100, 55]]].map(([name, base], ti) => {
  const steps = []; const cur = new Array(256).fill(0).map(() => [128, 128, 128]);
  for (let s = 0; s < 6; s++) {
    for (let p = 0; p < 256; p++) { const mix = (s + 1) / 6, n = hash(p, s, ti) - .5; for (let c = 0; c < 3; c++) cur[p][c] = Math.round(cur[p][c] * (1 - mix * .5) + (base[c] + n * 90 * (1 - mix * .4)) * mix * .5); }
    steps.push({ label: `step ${s + 1}`, rgb: cur.flat().map((v) => Math.max(0, Math.min(255, v))) });
  }
  return { name, size: 16, steps };
});
save(join(root, 'textures.json'), JSON.stringify({ placeholder: true, tiles }));
console.log('placeholder data written to', root);
