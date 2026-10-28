import { h, fit, loop, reduced } from '../lib/dom';
import { pal, fontReady } from '../lib/pal';
import { css } from '../lib/dom';

/**
 * The everyday pictures of /how: one animated drawing per chapter, on a 192 x 108 pixel canvas scaled up without smoothing,
 * in the game's own colour roles (read from the CSS variables) and its pixel font. Each is an analogy, not a recording, and says so
 * in its caption. `t` is seconds; under reduced motion each is drawn once, at the `still` time that shows its idea best.
 */
export const PW = 192, PH = 108;
type P = ReturnType<typeof pal> & { logoTop: string; logoSide: string };

const clamp = (v: number, a = 0, b = 1) => Math.min(b, Math.max(a, v));
const hs = (a: number, b = 0) => { let x = Math.imul(a * 374761393 + b * 668265263 + 1, 1274126177); x = (x ^ (x >>> 13)) >>> 0; x = Math.imul(x, 1103515245) >>> 0; return (x % 1024) / 1024; };
const hexRgb = (c: string) => { const n = parseInt(c.slice(1), 16); return [(n >> 16) & 255, (n >> 8) & 255, n & 255]; };
const mix = (a: string, b: string, f: number) => { const A = hexRgb(a), B = hexRgb(b); return '#' + A.map((v, i) => Math.round(v + (B[i] - v) * f).toString(16).padStart(2, '0')).join(''); };

class G {
  constructor(public x: CanvasRenderingContext2D, public P: P) {}
  r(x: number, y: number, w: number, h: number, c: string) { this.x.fillStyle = c; this.x.fillRect(Math.round(x), Math.round(y), Math.round(w), Math.round(h)); }
  box(x: number, y: number, w: number, h: number, c: string, fill?: string) { if (fill) this.r(x, y, w, h, fill); this.r(x, y, w, 1, c); this.r(x, y + h - 1, w, 1, c); this.r(x, y, 1, h, c); this.r(x + w - 1, y, 1, h, c); }
  disc(cx: number, cy: number, rad: number, c: string) { for (let dy = -rad; dy <= rad; dy++) { const hw = Math.floor(Math.sqrt(rad * rad - dy * dy + 0.5)); this.r(cx - hw, cy + dy, hw * 2 + 1, 1, c); } }
  line(x0: number, y0: number, x1: number, y1: number, c: string, dash = 0) {
    x0 = Math.round(x0); y0 = Math.round(y0); x1 = Math.round(x1); y1 = Math.round(y1);
    const dx = Math.abs(x1 - x0), dy = -Math.abs(y1 - y0), sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1; let e = dx + dy, i = 0;
    for (;;) { if (!dash || (i++ % (dash * 2)) < dash) this.r(x0, y0, 1, 1, c); if (x0 === x1 && y0 === y1) break; const e2 = 2 * e; if (e2 >= dy) { e += dy; x0 += sx; } if (e2 <= dx) { e += dx; y0 += sy; } }
  }
  text(s: string, x: number, y: number, c: string, size = 8, align: CanvasTextAlign = 'left') { const k = this.x; k.font = `${size}px "LK Pixel"`; k.textAlign = 'left'; k.textBaseline = 'alphabetic'; k.fillStyle = c; const u = s.toUpperCase(), w = align === 'left' ? 0 : k.measureText(u).width; k.fillText(u, Math.round(x - (align === 'center' ? w / 2 : align === 'right' ? w : 0)), Math.round(y)); } // whole-pixel start: a half-pixel start blurs every glyph
  tag(s: string, cx: number, y: number, c: string, bg: string) { const w = s.length * 4 + 4; this.r(cx - w / 2, y - 7, w, 9, bg); this.text(s, cx, y - 1, c, 8, 'center'); }
}
type Draw = (g: G, t: number) => void;

/* 1. A 33 ms stopwatch and a 400 KB suitcase that must be packed */
const suitcase: Draw = (g, t) => {
  const P = g.P; g.r(0, 0, PW, PH, P.stage);
  const cx = 44, cy = 54, R = 26, tick = Math.floor(t * 15) % 30;
  g.r(cx - 3, cy - R - 6, 6, 4, P.title);
  g.disc(cx, cy, R + 2, P.text); g.disc(cx, cy, R, P.panel);
  for (let dy = -R; dy <= R; dy++) for (let dx = -R; dx <= R; dx++) if (dx * dx + dy * dy <= R * R - 6) { let a = Math.atan2(dx, -dy); if (a < 0) a += Math.PI * 2; if (a <= (tick / 30) * Math.PI * 2) g.r(cx + dx, cy + dy, 1, 1, P.sel); }
  for (let i = 0; i < 30; i++) { const a = (i / 30) * Math.PI * 2, rr = R - 3; g.r(cx + Math.sin(a) * rr, cy - Math.cos(a) * rr, i % 5 === 0 ? 2 : 1, i % 5 === 0 ? 2 : 1, i % 5 === 0 ? P.text : P.ghost); }
  const a = (tick / 30) * Math.PI * 2; g.line(cx, cy, cx + Math.sin(a) * (R - 5), cy - Math.cos(a) * (R - 5), P.title); g.r(cx - 1, cy - 1, 3, 3, P.title);
  g.tag('33.3 ms', cx, 100, P.title, P.panel);
  // the suitcase: items fall in one by one and it ends exactly full
  const sx = 104, sy = 50, sw = 66, sh = 38;
  g.box(sx + 22, sy - 8, 22, 8, P.title); g.r(sx - 3, sy - 3, sw + 6, sh + 6, P.logoSide); g.box(sx - 3, sy - 3, sw + 6, sh + 6, P.title); g.r(sx, sy, sw, sh, P.dark);
  const items: [string, number, string][] = [['world', 12, P.info], ['creatures', 7, P.good], ['sound', 7, P.title], ['picture', 8, P.bad]];
  const T = t % 7.4; let rest = sy + sh;
  items.forEach(([name, hh, col], i) => {
    rest -= hh; const t0 = 0.4 + i * 1.1; if (T < t0) return;
    const f = Math.ceil(clamp((T - t0) / 0.5) * 5) / 5, y = rest - (1 - f) * (rest - 6);
    g.r(sx + 1, y, sw - 2, hh - 1, col); g.text(name, sx + 3, y + hh - 2, P.dark, 8);
  });
  if (T > 4.9 && Math.floor(T * 4) % 2 === 0) g.text('full', sx + sw / 2, sy + 2, P.good, 8, 'center');
  g.tag('400 KB', sx + sw / 2, 100, P.title, P.panel);
};

/* 2. A stage crew paints the scenery only ahead of the actor and clears what he has passed */
const crew: Draw = (g, t) => {
  const P = g.P; g.r(0, 0, PW, PH, P.stage);
  const floor = 80, mid = 96, W = 6, ax = t * 1.3;
  g.r(0, floor, PW, 5, P.sel); g.r(0, floor + 5, PW, 1, P.edge);
  for (let i = Math.floor(ax - 17); i <= Math.ceil(ax + 17); i++) {
    const x = mid + (i - ax) * W, d = Math.abs(i - ax), hgt = 14 + Math.floor(hs(i) * 38), right = i > ax;
    const frac = d <= 4 ? 1 : d <= 5 ? 5 - d : 0;
    if (x < -W || x > PW) continue;
    for (let y = 0; y < hgt; y += 3) g.r(x, floor - hgt + y, 1, 1, P.edge);
    g.r(x, floor - hgt, W - 1, 1, P.edge);
    if (frac > 0) {
      const ph = Math.round(hgt * frac), col = hs(i, 3) < 0.5 ? P.good : mix(P.good, P.info, 0.55);
      g.r(x, floor - ph, W - 1, ph, col); g.r(x, floor - ph, W - 1, 2, mix(col, P.text, 0.35));
      if (frac < 1 && right) g.r(x, floor - ph - 1, W - 1, 1, P.title);
    }
  }
  g.box(mid - 4.5 * W, 16, 9 * W - 1, floor - 16, P.title);
  // the actor
  const hop = Math.floor(t * 6) % 2; g.r(mid - 2, floor - 14 - hop, 5, 5, P.shout); g.r(mid - 3, floor - 9 - hop, 7, 6, P.bad); g.r(mid - 3, floor - 3, 2, 3 + hop, P.text); g.r(mid + 2, floor - 3, 2, 3 + hop, P.text);
  // painter on the right, eraser on the left
  const bx = mid + 4.5 * W + 4, sw = Math.floor(t * 4) % 2;
  g.r(bx, floor - 12, 4, 4, P.shout); g.r(bx - 1, floor - 8, 6, 8, P.info); g.r(bx - 5 - sw, floor - 10 + sw, 5, 2, P.title); g.r(bx - 7 - sw, floor - 11 + sw, 2, 4, P.good);
  const ex = mid - 4.5 * W - 9; g.r(ex, floor - 12, 4, 4, P.shout); g.r(ex - 1, floor - 8, 6, 8, P.ghost); g.r(ex + 5 - sw, floor - 9, 5, 3, P.text);
  g.tag('paint ahead', bx + 2, 14, P.dark, P.title); g.tag('clear behind', ex + 2, 14, P.text, P.edge);
  g.text('48 x 48 columns kept', mid, 100, P.muted, 8, 'center');
};

/* 3. A laser pointer from the eye through a stack of sugar cubes: the first cube it touches is what you see */
const laser: Draw = (g, t) => {
  const P = g.P; g.r(0, 0, PW, PH, P.stage);
  const C = 8, x0 = 72, base = 96, heights = [2, 3, 3, 2, 4, 5, 4, 3, 5, 6, 6, 5];
  const solid = (px: number, py: number) => { const i = Math.floor((px - x0) / C), hh = base - py; return i >= 0 && i < heights.length && hh >= 0 && hh < heights[i] * C; };
  const ex = 22, ey = 36, ang = (0.12 + (Math.sin(t * 0.8) * 0.5 + 0.5) * 0.46);
  let hx = ex, hy = ey, hit = false;
  for (let s = 0; s < 400; s += 0.5) { hx = ex + Math.cos(ang) * s; hy = ey + Math.sin(ang) * s; if (solid(hx, hy)) { hit = true; break; } if (hx > PW || hy > base) break; }
  const hi = Math.floor((hx - x0) / C), hj = Math.floor((base - hy) / C);
  heights.forEach((n, i) => { for (let j = 0; j < n; j++) { const on = hit && i === hi && j === hj; const X = x0 + i * C, Y = base - (j + 1) * C; g.r(X, Y, C - 1, C - 1, on ? P.title : P.muted); g.r(X, Y, C - 1, 1, on ? P.logoTop : P.text); g.r(X + C - 2, Y, 1, C - 1, on ? P.logoSide : P.ghost); } });
  g.r(0, base, PW, 12, P.panel);
  // the eye and the beam
  g.r(ex - 7, ey - 3, 14, 7, P.text); g.r(ex - 5, ey - 4, 10, 1, P.text); g.r(ex - 5, ey + 4, 10, 1, P.text); g.r(ex + 1, ey - 2, 4, 4, P.info); g.r(ex + 3, ey - 1, 2, 2, P.dark);
  g.line(ex + 6, ey, hx, hy, P.bad); g.line(ex + 6, ey + 1, hx, hy + 1, P.bad);
  if (hit && Math.floor(t * 6) % 2 === 0) { g.r(hx - 3, hy - 1, 7, 3, P.text); g.r(hx - 1, hy - 3, 3, 7, P.text); }
  g.text('your eye', ex, 56, P.muted, 8, 'center');
  g.tag('first cube touched = what you see', 96, 12, P.title, P.panel);
};

/* 4. A mosaic: lay one tile in every 2 x 2 square, then copy it to its three neighbours */
const mosaic: Draw = (g, t) => {
  const P = g.P; g.r(0, 0, PW, PH, P.stage);
  const ox = 36, oy = 14, C = 10, rows = ['iiiiii', 'iiiTii', 'gggggg', 'dddddd'];
  const col = (c: string) => c === 'i' ? P.info : c === 'T' ? P.title : c === 'g' ? P.good : mix(P.good, P.dark, 0.55);
  const T = t % 7.2, seeds: [number, number][] = []; for (let sy = 0; sy < 4; sy++) for (let sx = 0; sx < 6; sx++) seeds.push([sx, sy]);
  for (let y = 0; y < 8; y++) for (let x = 0; x < 12; x++) g.box(ox + x * C, oy + y * C, C - 1, C - 1, P.edge, P.panel);
  seeds.forEach(([sx, sy], k) => {
    const c = col(rows[sy][sx]), put = 0.2 + k * 0.1, copy = 3.4 + k * 0.08;
    if (T >= put) { g.r(ox + sx * 2 * C, oy + sy * 2 * C, C - 1, C - 1, c); if (T < copy) g.box(ox + sx * 2 * C, oy + sy * 2 * C, C - 1, C - 1, P.title); }
    if (T >= copy) for (const [dx, dy] of [[1, 0], [0, 1], [1, 1]]) { const f = clamp((T - copy) * 3); if (f > 0.34 * (dx + dy) - 0.2) g.r(ox + (sx * 2 + dx) * C, oy + (sy * 2 + dy) * C, C - 1, C - 1, mix(c, P.text, 0.12)); }
  });
  if (T < 3.4) { const k = Math.min(23, Math.floor((T - 0.2) / 0.1)); if (k >= 0) { const [sx, sy] = seeds[k]; g.r(ox + sx * 2 * C + 3, oy + sy * 2 * C - 9, 3, 9, P.shout); g.r(ox + sx * 2 * C + 2, oy + sy * 2 * C - 12, 5, 4, P.bad); } }
  g.tag(T < 3.4 ? 'lay one tile in four' : 'copy it to the other three', 96, 104, P.title, P.panel);
};

/* 5. A lamp and a hand asking: can the lamp see me? A wall in between and the hand stands in shadow */
const lamp: Draw = (g, t) => {
  const P = g.P; g.r(0, 0, PW, PH, P.dark);
  const lx = 22, ly = 38, gy = 84, T = t % 8;
  const wall = T < 2 ? 0 : T < 3 ? (T - 2) : T < 6 ? 1 : T < 7 ? 7 - T : 0, wx = 70, wh = 34 * wall;
  const blocked = (tx: number) => wall > 0.5 && tx > wx + 8 && ly + ((gy - ly) * (wx + 4 - lx)) / (tx - lx) > gy - wh;
  for (let i = 0; i < 15; i++) {
    const tx = 40 + i * 10, lit = blocked(tx + 5) ? 0 : clamp(1 - Math.abs(tx + 5 - lx) / 140, 0, 1), c = mix(P.dark, P.title, Math.round(lit * 6) / 6 * 0.9);
    g.r(tx, gy, 9, 12, c); g.r(tx, gy, 9, 1, mix(c, P.text, 0.3));
  }
  g.r(0, gy, 40, 12, P.title);
  g.r(lx - 2, ly, 4, gy - ly, P.edge); g.disc(lx, ly - 4, 6, P.title); g.disc(lx, ly - 4, 3, P.logoTop);
  for (let r = 0; r < 3; r++) { const rr = 10 + r * 5 + (Math.floor(t * 4) % 3); g.r(lx - rr, ly - 4 - 1, 2, 2, mix(P.dark, P.title, 0.5 - r * 0.15)); g.r(lx + rr, ly - 4 - 1, 2, 2, mix(P.dark, P.title, 0.5 - r * 0.15)); }
  if (wall > 0) g.r(wx, gy - wh, 8, wh, P.sel), g.box(wx, gy - wh, 8, wh, P.ghost);
  const hx = 148, hy = gy - 4, bl = blocked(hx);
  g.line(lx + 6, ly - 2, hx - 2, hy - 8, bl ? P.bad : P.good, 2);
  g.r(hx - 6, hy - 8, 12, 8, bl ? mix(P.shout, P.dark, 0.6) : P.shout); for (let f = 0; f < 4; f++) g.r(hx - 6 + f * 3, hy - 13, 2, 6, bl ? mix(P.shout, P.dark, 0.6) : P.shout); g.r(hx + 4, hy - 9, 4, 2, bl ? mix(P.shout, P.dark, 0.6) : P.shout);
  g.tag('can the lamp see me?', hx - 6, 40, P.dark, P.text); g.tag(bl ? 'no: shadow' : 'yes: lit', hx - 6, 54, bl ? P.bad : P.good, P.panel);
  g.text('light fades with distance: 13 blocks', 96, 106, P.muted, 8, 'center');
};

/* 6. A distant skyline of cardboard cutouts, flat and hazy; only what is near is built */
const cutout: Draw = (g, t) => {
  const P = g.P; const pan = t * 6;
  for (let y = 0; y < 62; y += 6) g.r(0, y, PW, 6, mix(P.info, P.text, 0.15 + (y / 62) * 0.35));
  g.r(150, 8, 10, 10, P.shout);
  const layer = (speed: number, gy: number, base: number, amp: number, seg: number, fog: number, seed: number) => {
    const off = pan * speed, col = mix(P.panel, mix(P.info, P.text, 0.45), fog);
    for (let x = 0; x < PW; x++) { const i = Math.floor((x + off) / seg), hh = base + hs(i, seed) * amp; g.r(x, gy - hh, 1, hh + 2, col); }
    for (let x = 0; x < PW; x += 1) { const i = Math.floor((x + off) / seg); if ((x + Math.floor(off)) % seg === 0 && hs(i, seed + 9) > 0.4) g.r(x, gy, 1, 4, mix(col, P.dark, 0.5)); }
  };
  layer(0.15, 62, 8, 18, 14, 0.8, 1); layer(0.3, 66, 10, 22, 11, 0.55, 2); layer(0.55, 70, 10, 24, 9, 0.3, 3);
  g.r(0, 70, PW, 38, mix(P.good, P.dark, 0.35));
  g.line(0, 70, PW, 70, P.good);
  // near blocks, really built: faces, edges and a grid of texture
  const off = pan * 3.2, S = 22;
  for (let k = -1; k < 10; k++) { const i = Math.floor(off / S) + k; if (hs(i, 40) < 0.45) continue; const x = i * S - off, hgt = S + Math.floor(hs(i, 41) * 2) * 8, y = 100 - hgt; g.r(x, y, S - 2, hgt, P.sel); g.r(x, y, S - 2, 3, P.good); g.r(x, y + 3, S - 2, 1, P.text); for (let yy = y + 8; yy < 100; yy += 6) g.r(x, yy, S - 2, 1, P.edge); g.r(x + S - 4, y, 2, hgt, P.dark); }
  g.r(0, 100, PW, 8, P.dark);
  g.tag('real blocks: 20', 40, 94, P.dark, P.good); g.tag('flat cutouts in haze: out to 56', 118, 30, P.dark, P.shout);
};

/* 7. A camera that focuses on the cross: sharp there, soft at the edge */
const camera: Draw = (g, t) => {
  const P = g.P; g.r(0, 0, PW, PH, P.stage);
  const fx = 96 + Math.round(Math.sin(t * 0.9) * 26), fy = 50 + Math.round(Math.cos(t * 0.7) * 10);
  const sx = 8, sy = 8, sw = 176, sh = 92;
  // a scene of small squares: fine where the focus is, coarse far from it
  for (let y = 0; y < sh; y += 2) for (let x = 0; x < sw; x += 2) {
    const d = Math.hypot((sx + x - fx) / 1.0, (sy + y - fy) * 1.4), cell = d < 24 ? 2 : d < 52 ? 4 : 8;
    const cx = Math.floor(x / cell) * cell, cy = Math.floor(y / cell) * cell;
    const v = hs(cx, cy), ground = cy > 52;
    g.r(sx + x, sy + y, 2, 2, ground ? mix(P.good, P.dark, 0.2 + v * 0.5) : mix(P.info, P.text, v * 0.25));
  }
  g.box(sx - 1, sy - 1, sw + 2, sh + 2, P.text);
  g.r(fx - 6, fy, 13, 1, P.title); g.r(fx, fy - 6, 1, 13, P.title);
  g.r(fx - 1, fy - 1, 3, 3, P.dark);
  g.tag('sharp at the cross', fx, sy + sh - 4, P.dark, P.title);
};

/* 7. A flip-book where you redraw only the part that moved */
const flipbook: Draw = (g, t) => {
  const P = g.P; g.r(0, 0, PW, PH, P.stage);
  const px = 10, py = 12, pw = 110, ph = 78;
  g.r(px, py, pw, ph, P.info); g.r(px, py + 56, pw, 22, P.good); g.disc(px + 88, py + 16, 7, P.title);
  g.r(px + 14, py + 34, 22, 22, P.sel); g.r(px + 14, py + 34, 22, 3, P.good);
  const ball = (tt: number) => ({ x: px + 12 + ((tt * 22) % 86), y: py + 54 - Math.abs(Math.sin(tt * 3)) * 34 });
  const b = ball(t), b0 = ball(t - 0.12);
  g.disc(Math.round(b.x), Math.round(b.y), 4, P.bad);
  const rx = Math.min(b.x, b0.x) - 6, ry = Math.min(b.y, b0.y) - 6, rw = Math.abs(b.x - b0.x) + 12, rh = Math.abs(b.y - b0.y) + 12;
  g.box(rx, ry, rw, rh, P.title); g.box(px - 1, py - 1, pw + 2, ph + 2, P.text);
  g.text('page', px + pw / 2, 8, P.muted, 8, 'center');
  // the display in strips of rows: only strips that touch the changed patch are sent
  const sx = 136, sy = 12, n = 15, sh = 5;
  g.text('display strips', sx + 22, 8, P.muted, 8, 'center');
  for (let i = 0; i < n; i++) { const y0 = py + (i / n) * ph, y1 = py + ((i + 1) / n) * ph, hit = y1 > ry && y0 < ry + rh; g.r(sx, sy + i * sh, hit ? 44 : 44, sh - 1, hit ? P.title : P.panel); if (!hit) g.r(sx + 1, sy + i * sh + 1, 42, sh - 3, mix(P.panel, P.edge, 0.4)); }
  g.line(rx + rw + 1, ry + rh / 2, sx - 3, sy + 37, P.title, 2);
  g.tag('redraw only the gold patch', 96, 104, P.title, P.panel);
};

/* 8. A pattern that grows like a crystal: the same recipe grows the same tile on every device */
const crystal: Draw = (g, t) => {
  const P = g.P; g.r(0, 0, PW, PH, P.stage);
  const N = 16, S = 4, seeds = [[3, 12], [9, 13], [13, 11]];
  const pri = (x: number, y: number) => { let m = 99; for (const [sx, sy] of seeds) m = Math.min(m, Math.hypot(x - sx, y - sy)); return m + hs(x, y + 7) * 5; };
  const cells: [number, number][] = []; for (let y = 0; y < N; y++) for (let x = 0; x < N; x++) cells.push([x, y]);
  cells.sort((a, b) => pri(a[0], a[1]) - pri(b[0], b[1]));
  const T = t % 7, prog = clamp(T / 4.6), shown = Math.floor(prog * prog * (3 - 2 * prog) * 256);
  const colour = (x: number, y: number) => {
    const blade = 3 + Math.floor(hs(x, 1) * 9) + (x % 3 === 0 ? 2 : 0), up = N - 1 - y;
    if (up < blade) return up > blade - 3 ? P.good : mix(P.good, P.dark, 0.35);
    return hs(x, y) > 0.86 ? P.title : hs(x, y) > 0.6 ? mix(P.logoSide, P.dark, 0.3) : mix(P.logoSide, P.dark, 0.55);
  };
  const draw = (ox: number, oy: number, name: string) => {
    g.box(ox - 2, oy - 2, N * S + 4, N * S + 4, P.edge, P.panel);
    for (let k = 0; k < shown; k++) { const [x, y] = cells[k]; g.r(ox + x * S, oy + y * S, S, S, colour(x, y)); }
    g.text(name, ox + (N * S) / 2, oy + N * S + 12, P.muted, 8, 'center');
  };
  draw(24, 18, 'device a'); draw(104, 18, 'device b');
  for (const [sx, sy] of seeds) if (shown < 60) { g.box(24 + sx * S - 1, 18 + sy * S - 1, S + 2, S + 2, P.title); g.box(104 + sx * S - 1, 18 + sy * S - 1, S + 2, S + 2, P.title); }
  g.text('=', 96, 54, P.title, 16, 'center');
  g.tag(shown >= 256 ? 'same recipe, same tile' : 'grown from three seeds', 96, 104, P.title, P.panel);
};

/* 9. A driver easing off the gas on a hill and speeding up again, one notch at a time */
const driver: Draw = (g, t) => {
  const P = g.P; const T = t % 9;
  const load = (tt: number) => 21 + (tt > 2 && tt < 6 ? 22 * Math.min(1, (tt - 2) / 0.8, (6 - tt) / 0.8) : 0);
  let lv = 0; for (let s = 0; s <= T; s += 0.4) { const cost = load(s) * (1 - 0.042 * lv); if (cost > 33.3 && lv < 13) lv++; else if (lv > 0 && load(s) * (1 - 0.042 * (lv - 1)) < 31) lv--; }
  const cost = load(T) * (1 - 0.042 * lv), speed = 1 - lv * 0.05, hill = load(T) > 30;
  for (let y = 0; y < 52; y += 4) g.r(0, y, PW, 4, mix(P.info, P.text, y / 52 * 0.4));
  for (let x = 0; x < PW; x++) { const i = Math.floor((x + t * 12) / 18); g.r(x, 40 - hs(i, 5) * 10, 1, 24, mix(P.good, P.dark, 0.5)); }
  const roadY = (x: number) => 62 - (hill ? 8 * Math.sin(clamp(x / PW) * Math.PI) : 0);
  for (let x = 0; x < PW; x++) { g.r(x, roadY(x), 1, 8, P.edge); g.r(x, roadY(x), 1, 1, P.ghost); }
  for (let x = -((t * 40 * speed) % 24); x < PW; x += 24) g.r(x, roadY(x) + 4, 10, 1, P.title);
  const cx = 56, cy = roadY(cx) - 9 - (hill ? 2 : 0);
  g.r(cx, cy + 3, 28, 7, P.bad); g.r(cx + 6, cy - 1, 14, 5, P.bad); g.r(cx + 8, cy, 10, 3, P.info);
  for (const wx of [cx + 4, cx + 21]) { g.disc(wx + 2, cy + 10, 3, P.dark); g.r(wx + 2 + Math.round(Math.cos(t * 12 * speed) * 2), cy + 10 + Math.round(Math.sin(t * 12 * speed) * 2), 1, 1, P.text); }
  g.r(PW - 46, 4, 40, 12, P.panel); g.r(PW - 42, 8 + lv * 0.4, 8, 5, lv ? P.muted : P.good);
  g.text('gas', PW - 30, 13, P.muted, 8);
  // the gauge: this frame's cost against the line, and the 14 levels
  g.r(0, 76, PW, 32, P.panel);
  g.text('frame cost', 8, 88, P.muted, 8); g.box(56, 80, 100, 9, P.edge, P.dark);
  g.r(57, 81, Math.min(98, cost * 2.2), 7, cost > 33.3 ? P.bad : P.good); g.r(56 + 33.3 * 2.2, 77, 2, 15, P.text);
  g.text('33.3', 160, 88, P.text, 8);
  g.text('detail level', 8, 103, P.muted, 8);
  for (let i = 0; i < 14; i++) g.r(64 + i * 6.4, 95, 5, 8, i === lv ? P.title : i < lv ? P.sel : P.dark);
  g.text(String(lv), 164, 103, P.title, 8);
};

/* 10. A thermometer you read against a forecast you only trust so far */
const forecast: Draw = (g, t) => {
  const P = g.P; g.r(0, 0, PW, PH, P.stage);
  const col = (cx: number, title: string, sub: string, c: string) => { g.box(cx - 28, 10, 56, 74, c, P.panel); g.text(title, cx, 96, c, 8, 'center'); g.text(sub, cx, 105, P.muted, 8, 'center'); };
  col(34, 'measured', 'on a mac', P.good); col(96, 'modelled', 'on the chip', P.info); col(158, 'not yet', 'a real board', P.bad);
  // thermometer
  const lvl = 20 + Math.round((Math.sin(t * 1.3) * 0.5 + 0.5) * 12);
  g.r(31, 18, 6, 52, P.dark); g.box(30, 17, 8, 54, P.text); g.disc(34, 70, 6, P.dark); g.disc(34, 70, 5, P.bad); g.r(32, 70 - lvl, 4, lvl, P.bad);
  for (let i = 0; i < 6; i++) g.r(40, 22 + i * 8, i % 2 ? 3 : 5, 1, P.ghost);
  // forecast: sun, cloud, rain, with a question mark
  const k = Math.floor(t / 1.2) % 3, cx = 96, cy = 40;
  g.box(cx - 17, cy - 16, 34, 32, P.edge, P.dark);
  if (k === 0) { g.disc(cx, cy, 7, P.title); for (let i = 0; i < 8; i++) { const a = (i / 8) * Math.PI * 2 + t * 0.5; g.r(cx + Math.cos(a) * 11, cy + Math.sin(a) * 11, 2, 2, P.title); } }
  else { g.disc(cx - 5, cy, 6, P.text); g.disc(cx + 4, cy - 2, 7, P.text); g.r(cx - 11, cy, 24, 6, P.text); if (k === 2) for (let i = 0; i < 4; i++) g.r(cx - 8 + i * 6, cy + 9 + ((Math.floor(t * 8) + i * 3) % 6), 1, 3, P.info); }
  g.text('?', cx + 14, cy - 10, P.info, 16, 'center');
  // an empty chip socket
  g.box(146, 28, 24, 24, P.dim, P.dark); g.box(152, 34, 12, 12, P.dim); for (let i = 0; i < 4; i++) { g.r(143, 32 + i * 5, 3, 2, P.dim); g.r(170, 32 + i * 5, 3, 2, P.dim); g.r(150 + i * 5, 25, 2, 3, P.dim); g.r(150 + i * 5, 52, 2, 3, P.dim); }
  if (Math.floor(t * 2) % 2) g.text('?', 158, 44, P.bad, 8, 'center');
};

const PICS: Record<string, { draw: Draw; still: number; alt: string }> = {
  suitcase: { draw: suitcase, still: 6, alt: 'A stopwatch that ticks 30 times a second beside a small suitcase being packed until it is exactly full.' },
  crew: { draw: crew, still: 20, alt: 'A stage crew paints scenery columns just ahead of an actor and clears the columns he has left behind.' },
  laser: { draw: laser, still: 1.5, alt: 'A laser beam from an eye passes through a staircase of sugar cubes and lights the first cube it touches.' },
  mosaic: { draw: mosaic, still: 6.5, alt: 'A mosaic where one tile is laid in every two by two square and then copied to its three neighbours.' },
  lamp: { draw: lamp, still: 4, alt: 'A lamp lights the ground less and less with distance. A wall slides in and the hand behind it is in shadow.' },
  cutout: { draw: cutout, still: 4, alt: 'Real blocks in front, and behind them flat cardboard cutouts of hills in haze that slide slowly past.' },
  camera: { draw: camera, still: 1, alt: 'A camera picture made of squares. Around a moving cross the squares are small and sharp; toward the edge they get bigger and coarser.' },
  flipbook: { draw: flipbook, still: 1.1, alt: 'A bouncing ball on a page; only the small gold patch around the ball is redrawn, and only the display strips it touches are sent.' },
  crystal: { draw: crystal, still: 5.5, alt: 'The same grass tile grows pixel by pixel from three seeds on two different devices and comes out identical.' },
  driver: { draw: driver, still: 3.6, alt: 'A car slows on a hill as the detail level climbs one notch at a time, and speeds up again afterwards.' },
  forecast: { draw: forecast, still: 1, alt: 'A thermometer marked measured, a forecast marked modelled, and an empty chip socket marked not yet.' },
};

/** A picture box that animates only while it is on screen, and draws one still frame under reduced motion. */
export function picture(id: string): { el: HTMLElement; redraw: () => void } {
  const def = PICS[id];
  const cv = h('canvas', { class: 'px picv', width: PW, height: PH, role: 'img', 'aria-label': def.alt }) as HTMLCanvasElement;
  const { vis } = fit(PW / PH, cv);
  const ctx = cv.getContext('2d')!;
  const run = (t: number) => { ctx.imageSmoothingEnabled = false; def.draw(new G(ctx, { ...pal(), logoTop: css('--logo-top'), logoSide: css('--logo-side') }), t); };
  const redraw = () => run(reduced() ? def.still : performance.now() / 1000);
  void fontReady(8).then(redraw);
  redraw();
  if (!reduced()) { let acc = 0; loop(cv, (_t, dt) => { acc += dt; if (acc < 66) return; acc = 0; run(performance.now() / 1000); }); }
  return { el: vis, redraw };
}
