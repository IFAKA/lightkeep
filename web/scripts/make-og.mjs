// Builds public/og.png (1200x630) from a real captured final.png plus type, rendered by headless Chromium (playwright).
import { readFileSync, writeFileSync } from 'node:fs';
import { join, dirname } from 'node:path';
import { fileURLToPath } from 'node:url';
const root = join(dirname(fileURLToPath(import.meta.url)), '..');
const scene = process.argv[2] || 'meadow_day';
const dir = join(root, 'public', 'data', scene);
const img = 'data:image/png;base64,' + readFileSync(join(dir, 'final.png')).toString('base64');
const meta = JSON.parse(readFileSync(join(dir, 'meta.json'), 'utf8'));
const font = (f) => 'data:font/woff2;base64,' + readFileSync(join(root, 'src/fonts', f)).toString('base64');
const ttf = 'data:font/ttf;base64,' + readFileSync(join(root, 'src/fonts/lk-pixel.ttf')).toString('base64');
// colours: the game's kit.c roles (see the table at the top of src/style.css)
const html = `<style>
@font-face{font-family:B;src:url(${font('bricolage-grotesque-latin-wght-normal.woff2')});font-weight:200 800}
@font-face{font-family:P;src:url(${ttf})}
body{margin:0;width:1200px;height:630px;background:#101018;color:#fff;font-family:P;display:flex;overflow:hidden}
.t{padding:64px 0 56px 64px;width:520px;display:flex;flex-direction:column;justify-content:space-between}
h1{font-size:72px;line-height:1.15;margin:0;font-weight:400;color:#ffeb8c;text-shadow:0 -4px 0 #fffbd6,0 4px 0 #8c6529,0 8px 0 #8c6529}
h1 em{font-style:normal;color:#ffdf6b}
p{font:22px/1.4 B;margin:0;color:#adaebd}
.k{font-size:24px;color:#7b82a5;text-transform:uppercase}
img{image-rendering:pixelated;width:640px;height:480px;margin:75px 40px 0 0;border:4px solid #5a597b;align-self:flex-start}
</style><div class=t><div class=k>Frame teardown</div><h1>LIGHTKEEP<br><em>400 KB.</em><br>33.3 MS.</h1><p>${meta.counts.rays.toLocaleString('en-US')} rays traced for this one 320x240 frame.</p></div><img src="${img}">`;
const { chromium } = await import('playwright');
const b = await chromium.launch({ channel: process.env.FIT_CHANNEL }); const p = await b.newPage({ viewport: { width: 1200, height: 630 } });
await p.setContent(html); await p.evaluate(() => document.fonts.ready);
writeFileSync(join(root, 'public/og.png'), await p.screenshot({ type: 'png' }));
await b.close();
console.log('public/og.png written from ' + scene);
