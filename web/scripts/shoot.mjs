// Screenshots every module at 1440x900 and 390x844. Usage: node scripts/shoot.mjs http://localhost:4173 shots [section,...]
import { chromium } from 'playwright';
import { mkdirSync } from 'node:fs';
const [url = 'http://localhost:4173', out = 'shots', only] = process.argv.slice(2);
mkdirSync(out, { recursive: true });
const ids = ['top', 'believe', 'world', 'clips', 'far', 'do', 'mid', 'teardown', 'dirty', 'textures', 'budget', 'limits', 'notify'];
const b = await chromium.launch({ args: ['--use-gl=angle', '--use-angle=swiftshader', '--enable-unsafe-swiftshader', '--ignore-gpu-blocklist'] });
for (const [name, vp] of [['desk', { width: 1440, height: 900 }], ['phone', { width: 390, height: 844 }]]) {
  const p = await b.newPage({ viewport: vp, deviceScaleFactor: 1 });
  p.on('console', (m) => { if (['error', 'warning'].includes(m.type())) console.log(`[${name}] ${m.type()}: ${m.text()}`); });
  p.on('pageerror', (e) => console.log(`[${name}] PAGEERROR ${e.message}`));
  await p.goto(url, { waitUntil: 'networkidle' });
  for (const id of ids) {
    if (only && !only.split(',').includes(id)) continue;
    const el = await p.$('#' + id); if (!el) continue;
    if (!(await el.isVisible())) { console.log(`[${name}] ${id} hidden`); continue; }
    await el.scrollIntoViewIfNeeded(); await p.evaluate((i) => document.getElementById(i)?.scrollIntoView(), id);
    await p.waitForTimeout(1800);
    await el.screenshot({ path: `${out}/${name}-${id}.png`, animations: 'disabled' });
  }
  const ov = await p.evaluate(() => document.documentElement.scrollWidth - innerWidth);
  console.log(`[${name}] horizontal overflow px: ${ov}`);
  await p.close();
}
await b.close();
