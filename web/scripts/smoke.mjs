// Smoke test (no browser): build output exists, budgets are met, data contract is sane.
import { existsSync, readdirSync, readFileSync, statSync } from 'node:fs';
import { gzipSync } from 'node:zlib';
import { join, dirname } from 'node:path';
import { fileURLToPath } from 'node:url';
const root = join(dirname(fileURLToPath(import.meta.url)), '..');
const dist = join(root, 'dist');
const fails = [];
const ok = (c, m) => { console.log((c ? 'ok   ' : 'FAIL ') + m); if (!c) fails.push(m); };
ok(existsSync(join(dist, 'index.html')), 'dist/index.html exists (run npm run build first)');
if (existsSync(join(dist, 'assets'))) {
  const html = readFileSync(join(dist, 'index.html'), 'utf8');
  const entry = [...html.matchAll(/<script[^>]+src="([^"]+)"/g)].map((m) => m[1]);
  ok(entry.length > 0, 'index.html loads a module script');
  const gz = (f) => gzipSync(readFileSync(join(dist, f))).length;
  const initial = entry.reduce((a, f) => a + gz(f.replace(/^\//, '')), 0);
  const preload = [...html.matchAll(/modulepreload[^>]+href="([^"]+)"/g)].map((m) => gz(m[1].replace(/^\//, '')));
  const total = initial + preload.reduce((a, b) => a + b, 0);
  ok(total < 200 * 1024, `initial JS ${(total / 1024).toFixed(1)} KB gzip < 200 KB`);
  const js = readdirSync(join(dist, 'assets')).filter((f) => f.endsWith('.js'));
  ok(js.length >= 1 && !js.some((f) => /three/i.test(f)), 'no 3D library in the build (' + js.join(', ') + ')');
  ok(/<img[^>]+src="\/data\/clips\/showreel\.jpg"/.test(html) && /rel="preload"[^>]+showreel\.jpg/.test(html), 'hero poster is static HTML and preloaded');
  ok(/<title>[^<]+/.test(html) && /og:image/.test(html) && /name="description"/.test(html) && /rel="icon"/.test(html), 'title, description, og:image, favicon present');
  ok(/<h1/.test(html) && /<main/.test(html), 'semantic h1 + main');
  ok(!/google-analytics|gtag|segment\.com|plausible|fbq/.test(html), 'no tracking snippets');
}
ok(existsSync(join(dist, 'how', 'index.html')), 'dist/how/index.html exists (page 2)');
if (existsSync(join(dist, 'how', 'index.html'))) {
  const hh = readFileSync(join(dist, 'how', 'index.html'), 'utf8'), home = readFileSync(join(dist, 'index.html'), 'utf8');
  ok(/<h1/.test(hh) && /<main/.test(hh) && /<title>[^<]+/.test(hh) && /name="description"/.test(hh), 'how: h1, main, title, description');
  for (let i = 1; i <= 10; i++) ok(new RegExp(`id="c${i}"`).test(hh), `how: chapter c${i} present`);
  ok(/id="recap"/.test(hh) && /id="notify"/.test(hh), 'how: recap and notify present');
  ok(!/id="(speed|proof|dirty|textures|teardown|budget)"/.test(home) && /href="\/how"/.test(home), 'game page has no under-the-hood modules and links to /how');
  ok(!/google-analytics|gtag|segment\.com|plausible|fbq/.test(hh), 'how: no tracking snippets');
}
const data = join(dist, 'data');
if (existsSync(data)) {
  for (const f of ['budget.json', 'world.json', 'distance.json', 'textures.json', 'clips/meadow_walk.mp4', 'clips/meadow_walk.jpg', 'clips/night_torches.mp4', 'clips/vista_turn.mp4', 'clips/budget_walk.mp4']) ok(existsSync(join(data, f)), f + ' present in dist');
  const b = JSON.parse(readFileSync(join(data, 'budget.json'), 'utf8'));
  ok(Array.isArray(b.frames) && b.frames.length > 0 && Array.isArray(b.functions), 'budget.json has frames[] and functions[]');
  const sum = b.functions.reduce((a, f) => a + f.share, 0);
  ok(sum > 0.5 && sum <= 1.001, `listed function shares sum to ${sum.toFixed(3)} (top functions only, <= 1)`);
  const dirs = readdirSync(data).filter((n) => statSync(join(data, n)).isDirectory() && existsSync(join(data, n, 'meta.json')));
  ok(dirs.length > 0, 'scenes: ' + dirs.join(', '));
  for (const d of dirs) { const m = JSON.parse(readFileSync(join(data, d, 'meta.json'), 'utf8')); ok(m.passes.every((p) => existsSync(join(data, d, p + '.png'))), `${d}: every listed pass has its png`); }
  const ph = [...[...dirs.map((d) => join(data, d, 'meta.json')), join(data, 'budget.json')]].some((p) => /"placeholder"\s*:\s*true/.test(readFileSync(p, 'utf8')));
  console.log(ph ? 'note: dist contains PLACEHOLDER data (banner shows; production build would have refused)' : 'data is real');
}
if (fails.length) { console.error(`\n${fails.length} check(s) failed`); process.exit(1); }
