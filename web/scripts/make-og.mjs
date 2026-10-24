// Builds public/og.png (1200x630) from a real captured final.png plus type, rendered by headless Chromium (playwright).
import { readFileSync, writeFileSync, existsSync } from 'node:fs';
import { join, dirname } from 'node:path';
import { fileURLToPath } from 'node:url';
const root = join(dirname(fileURLToPath(import.meta.url)), '..');
const scene = process.argv[2] || 'meadow_day';
const dir = join(root, 'public', 'data', scene);
const img = 'data:image/png;base64,' + readFileSync(join(dir, 'final.png')).toString('base64');
const meta = JSON.parse(readFileSync(join(dir, 'meta.json'), 'utf8'));
const font = (f) => 'data:font/woff2;base64,' + readFileSync(join(root, 'src/fonts', f)).toString('base64');
const html = `<style>
@font-face{font-family:B;src:url(${font('bricolage-grotesque-latin-wght-normal.woff2')});font-weight:200 800}
@font-face{font-family:M;src:url(${font('jetbrains-mono-latin-400-normal.woff2')})}
body{margin:0;width:1200px;height:630px;background:#14110f;color:#f1ebe0;font-family:B;display:flex;overflow:hidden}
.t{padding:64px 0 56px 64px;width:520px;display:flex;flex-direction:column;justify-content:space-between}
h1{font-size:76px;line-height:.95;margin:0;font-weight:700;letter-spacing:-.02em}
h1 em{font-style:normal;color:#ffb347}
p{font:22px/1.4 M;margin:0;color:#cdbfa8}
.k{font:18px M;color:#ffb347;letter-spacing:.12em;text-transform:uppercase}
img{image-rendering:pixelated;width:640px;height:480px;margin:75px 40px 0 0;border:2px solid #ffb347;align-self:flex-start;box-shadow:12px 12px 0 #2a221b}
</style><div class=t><div class=k>Frame teardown</div><h1>LIGHTKEEP<br><em>400 KB.</em><br>30 fps.</h1><p>${meta.counts.rays} rays, one 320x240 frame, 33.3 ms.</p></div><img src="${img}">`;
const { chromium } = await import('playwright');
const b = await chromium.launch(); const p = await b.newPage({ viewport: { width: 1200, height: 630 } });
await p.setContent(html); await p.evaluate(() => document.fonts.ready);
writeFileSync(join(root, 'public/og.png'), await p.screenshot({ type: 'png' }));
await b.close();
const ph = meta.placeholder === true;
const marker = join(root, 'public/og.placeholder');
if (ph) writeFileSync(marker, 'og.png was generated from placeholder data; rerun npm run og with real data\n'); else if (existsSync(marker)) (await import('node:fs')).unlinkSync(marker);
console.log('public/og.png written' + (ph ? ' (PLACEHOLDER)' : ''));
