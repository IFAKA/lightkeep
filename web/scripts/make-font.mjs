// Builds src/fonts/lk-pixel.ttf from the game's own 3x5 font (games/lightkeep/ui.c, `glyphs[]`), so the page letters ARE the game's.
// No dependencies: writes the TrueType tables by hand. Usage: node scripts/make-font.mjs [path/to/ui.c]
// Metrics: 1 game pixel = 128 units, em = 8 px = 1024 units. Set font-size in multiples of 8 px for crisp pixels (24, 32, 48, 64 ...).
import { readFileSync, writeFileSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';
const here = dirname(fileURLToPath(import.meta.url));
const src = readFileSync(process.argv[2] ?? join(here, '../../games/lightkeep/ui.c'), 'utf8');
const body = src.slice(src.indexOf('glyphs[] = {') + 12, src.indexOf('};', src.indexOf('glyphs[] = {')));
const gl = [...body.replace(/\/\*.*?\*\//g, '').matchAll(/"([.#|]*)"/g)].map((m) => m[1]);
const PX = 128, UPM = 1024, ASC = 7 * PX, DESC = 2 * PX, N = gl.length + 1; // glyph 0 = .notdef
const rows = gl.map((g) => g.split('|'));
const adv = rows.map((r) => (Math.max(...r.map((x) => x.length)) + 1) * PX);
const glyphs = [{ adv: 4 * PX, rects: [] }, ...rows.map((r, i) => {
  const rects = [];
  r.forEach((line, ry) => { for (let x = 0; x < line.length;) { if (line[x] !== '#') { x++; continue; } let e = x; while (line[e] === '#') e++; rects.push([x * PX, (4 - ry) * PX, e * PX, (5 - ry) * PX + (ry > 0 ? 0 : 0)]); x = e; } });
  return { adv: adv[i], rects };
})];
// notdef: a box outline
glyphs[0].rects = [[0, 0, PX, 5 * PX], [3 * PX, 0, 4 * PX, 5 * PX], [PX, 0, 3 * PX, PX], [PX, 4 * PX, 3 * PX, 5 * PX]];
const u16 = (v) => { const b = Buffer.alloc(2); b.writeUInt16BE(v & 0xffff); return b; };
const i16 = (v) => { const b = Buffer.alloc(2); b.writeInt16BE(v); return b; };
const u32 = (v) => { const b = Buffer.alloc(4); b.writeUInt32BE(v >>> 0); return b; };
const cat = (...a) => Buffer.concat(a);
// glyf: one rectangle per horizontal run; rows overlap by 1 unit so no seams show (nonzero fill)
const glyf = [], loca = [0]; let len = 0;
for (const g of glyphs) {
  let b = Buffer.alloc(0);
  if (g.rects.length) {
    const r = g.rects.map(([x0, y0, x1, y1]) => [x0, y0, x1, y1 + 1]);
    const xs = r.flatMap((q) => [q[0], q[2]]), ys = r.flatMap((q) => [q[1], q[3]]);
    const pts = r.flatMap(([x0, y0, x1, y1]) => [[x0, y0], [x0, y1], [x1, y1], [x1, y0]]); // clockwise
    const ends = r.map((_, i) => i * 4 + 3);
    let px = 0, py = 0; const fx = [], fy = [];
    for (const [x, y] of pts) { fx.push(i16(x - px)); fy.push(i16(y - py)); px = x; py = y; }
    b = cat(i16(r.length), i16(Math.min(...xs)), i16(Math.min(...ys)), i16(Math.max(...xs)), i16(Math.max(...ys)), ...ends.map(u16), u16(0), Buffer.alloc(pts.length, 1), ...fx, ...fy);
    if (b.length % 2) b = cat(b, Buffer.alloc(1));
  }
  glyf.push(b); len += b.length; loca.push(len);
}
// cmap format 4: ' '..'_' -> glyphs, a..z -> capitals, nbsp, curly quotes and dashes
const gid = (c) => c - 0x20 + 1;
const segs = [[0x20, 0x5f, gid(0x20) - 0x20], [0x61, 0x7a, gid(0x41) - 0x61], [0xa0, 0xa0, gid(0x20) - 0xa0], [0x2013, 0x2013, gid(0x2d) - 0x2013], [0x2014, 0x2014, gid(0x2d) - 0x2014], [0x2018, 0x2018, gid(0x27) - 0x2018], [0x2019, 0x2019, gid(0x27) - 0x2019], [0x2212, 0x2212, gid(0x2d) - 0x2212], [0xffff, 0xffff, 1]];
const sc = segs.length;
const cmap4 = cat(u16(4), u16(16 + sc * 8), u16(0), u16(sc * 2), u16(2 * 2 ** Math.floor(Math.log2(sc))), u16(Math.floor(Math.log2(sc))), u16(sc * 2 - 2 ** (Math.floor(Math.log2(sc)) + 1)),
  ...segs.map((s) => u16(s[1])), u16(0), ...segs.map((s) => u16(s[0])), ...segs.map((s) => u16(s[2])), ...segs.map(() => u16(0)));
const cmap = cat(u16(0), u16(1), u16(3), u16(1), u32(12), cmap4);
const head = (adj) => cat(u32(0x00010000), u32(0x00010000), u32(adj), u32(0x5f0f3cf5), u16(0x0003), u16(UPM), Buffer.alloc(16), i16(0), i16(-DESC), i16(6 * PX), i16(ASC), u16(0), u16(8), i16(2), i16(1), i16(0));
const hhea = cat(u32(0x00010000), i16(ASC), i16(-DESC), i16(0), u16(Math.max(...glyphs.map((g) => g.adv))), i16(0), i16(0), i16(6 * PX), i16(1), i16(0), i16(0), Buffer.alloc(8), i16(0), u16(N));
const maxp = cat(u32(0x00010000), u16(N), u16(80), u16(8), u16(0), u16(0), u16(1), u16(0), u16(0), u16(0), u16(0), u16(0), u16(0), u16(0), u16(0));
const hmtx = cat(...glyphs.map((g) => cat(u16(g.adv), i16(0))));
const names = ['', 'LK Pixel', 'Regular', 'LK Pixel Regular', '', 'LK Pixel Regular', 'LKPixel-Regular'];
const nameIds = [1, 2, 4, 6]; const nrec = nameIds.length;
const strs = nameIds.map((id) => Buffer.from(names[id === 6 ? 6 : id === 4 ? 3 : id], 'utf16le').swap16());
let off = 0; const recs = nameIds.map((id, i) => { const r = cat(u16(3), u16(1), u16(0x409), u16(id), u16(strs[i].length), u16(off)); off += strs[i].length; return r; });
const name = cat(u16(0), u16(nrec), u16(6 + nrec * 12), ...recs, ...strs);
const os2 = cat(u16(3), i16(3 * PX), u16(400), u16(5), u16(0), Buffer.alloc(20), i16(0), Buffer.alloc(10), u32(1), u32(0), u32(0), u32(0), Buffer.from('LKPX'), u16(0x40), u16(0x20), u16(0x2212), i16(ASC), i16(-DESC), i16(0), u16(ASC), u16(DESC), u32(1), u32(0), i16(3 * PX), i16(5 * PX), u16(0), u16(0x20), u16(1));
const post = cat(u32(0x00030000), u32(0), i16(-PX), i16(PX), u32(1), Buffer.alloc(16));
const tables = { 'OS/2': os2, cmap, glyf: cat(...glyf), head: head(0), hhea, hmtx, loca: cat(...loca.map(u32)), maxp, name, post };
const sum = (b) => { let s = 0; const p = cat(b, Buffer.alloc((4 - (b.length % 4)) % 4)); for (let i = 0; i < p.length; i += 4) s = (s + p.readUInt32BE(i)) >>> 0; return s; };
const tags = Object.keys(tables).sort(); const n = tags.length;
let o = 12 + n * 16; const dir = [], data = [];
// head.indexToLocFormat = 1 (long)
tables.head.writeInt16BE(1, 50);
for (const t of tags) { const b = tables[t]; dir.push(cat(Buffer.from(t), u32(sum(b)), u32(o), u32(b.length))); const p = cat(b, Buffer.alloc((4 - (b.length % 4)) % 4)); data.push(p); o += p.length; }
const es = 2 ** Math.floor(Math.log2(n));
let file = cat(u32(0x00010000), u16(n), u16(es * 16), u16(Math.log2(es)), u16(n * 16 - es * 16), ...dir, ...data);
const adj = (0xb1b0afba - sum(file)) >>> 0;
const hi = tags.indexOf('head'); const headOff = file.readUInt32BE(12 + hi * 16 + 8); file.writeUInt32BE(adj, headOff + 8);
writeFileSync(join(here, '../src/fonts/lk-pixel.ttf'), file);
console.log(`lk-pixel.ttf: ${gl.length} glyphs, ${file.length} bytes`);
