// One-viewport check: every section, at its anchor, shows heading + visual + control inside the viewport, below the bar.
// Usage: node scripts/fit.mjs [url] [outdir]   (needs a running preview; writes PNGs of each section at each size)
import { chromium } from 'playwright';
import { mkdirSync } from 'node:fs';
const [url = 'http://localhost:4793', out = '/tmp/fit'] = process.argv.slice(2);
mkdirSync(out, { recursive: true });
const SIZES = [[1440, 800], [1280, 720], [1920, 1080], [390, 844]];
const IDS = ['top', 'believe', 'world', 'clips', 'far', 'do', 'mid', 'teardown', 'dirty', 'textures', 'budget', 'limits', 'notify'];
// what must be fully visible, per section: heading, the visual, the control
const PARTS = {
  top: { head: 'h1', vis: '.fit', ctl: '.acts' },
  clips: { head: 'h2', vis: '.fit', ctl: '.ctl-row' },
  world: { head: 'h2', vis: '.pair', ctl: '.ctl-row' },
  believe: { head: 'h2', vis: '.fit', ctl: '.cta' },
  do: { head: 'h2', vis: '.fit', ctl: '.fit' },
  limits: { head: 'h2', vis: '.limits', ctl: 'summary' },
  far: { head: 'h2', vis: '.fit', ctl: 'input[type=range]' },
  teardown: { head: 'h2', vis: '.fit', ctl: 'input[type=range]' },
  mid: { head: 'h2', vis: '.cta', ctl: '.cta' },
  dirty: { head: 'h2', vis: '.fit', ctl: '.seg' },
  textures: { head: 'h2', vis: '.fit', ctl: 'input[type=range]' },
  budget: { head: 'h2', vis: '.spark', ctl: 'input[type=range]' },
  notify: { head: 'h2', vis: 'form', ctl: 'form button' },
};
const b = await chromium.launch({ args: ['--use-gl=angle', '--use-angle=swiftshader', '--enable-unsafe-swiftshader', '--ignore-gpu-blocklist'] });
const rows = []; let bad = 0;
for (const [W, H] of SIZES) {
  const p = await b.newPage({ viewport: { width: W, height: H }, deviceScaleFactor: 1 });
  p.on('pageerror', (e) => console.log(`PAGEERROR ${W}x${H} ${e.message}`));
  await p.goto(url, { waitUntil: 'networkidle' });
  await p.addStyleTag({ content: 'html{scroll-behavior:auto!important}' });
  // walk the page once so every lazy module mounts
  for (const id of IDS) { await p.evaluate((i) => document.getElementById(i)?.scrollIntoView(), id); await p.waitForTimeout(500); }
  await p.waitForTimeout(800);
  for (const id of IDS) {
    const vis = await p.evaluate((i) => { const e = document.getElementById(i); return !!e && !e.hidden; }, id);
    if (!vis) { rows.push([id, `${W}x${H}`, 'hidden']); continue; }
    await p.evaluate((i) => window.scrollTo(0, document.getElementById(i).offsetTop), id);
    await p.waitForTimeout(700);
    const r = await p.evaluate(([i, parts]) => {
      const s = document.getElementById(i), bar = document.getElementById('bar').getBoundingClientRect().bottom, vw = innerWidth, vh = innerHeight;
      const res = { sectionH: Math.round(s.getBoundingClientRect().height), top: Math.round(s.getBoundingClientRect().top), fails: [] };
      for (const [k, sel] of Object.entries(parts)) {
        const els = [...s.querySelectorAll(sel)].filter((e) => e.getClientRects().length);
        if (!els.length) { res.fails.push(`${k}:missing(${sel})`); continue; }
        const e = k === 'ctl' && els.length > 1 ? els[0] : els[0], q = e.getBoundingClientRect();
        if (q.top < bar - 1 || q.bottom > vh + 1 || q.left < -1 || q.right > vw + 1) res.fails.push(`${k}:out(${Math.round(q.top)}..${Math.round(q.bottom)} of ${bar}..${vh})`);
        if (q.width < 4 || q.height < 4) res.fails.push(`${k}:empty`);
      }
      // nothing interactive may be cut by the bar or the bottom edge
      for (const e of s.querySelectorAll('button,a.cta,input,canvas.px,.fit')) {
        if (!e.getClientRects().length || e.closest('.more-in') || e.closest('[hidden]')) continue;
        const q = e.getBoundingClientRect();
        if (q.height > 0 && (q.top < bar - 1 || q.bottom > vh + 1)) { res.fails.push(`cut:${e.tagName.toLowerCase()}.${(e.className || '').toString().split(' ')[0]}(${Math.round(q.top)}..${Math.round(q.bottom)})`); break; }
      }
      if (document.documentElement.scrollWidth > vw) res.fails.push('h-overflow');
      if (res.sectionH > vh + 1) res.fails.push(`section>${vh}`);
      return res;
    }, [id, PARTS[id]]);
    await p.screenshot({ path: `${out}/${W}x${H}-${id}.png` });
    rows.push([id, `${W}x${H}`, r.fails.length ? 'NO ' + r.fails.join(' ') : 'yes']);
    if (r.fails.length) bad++;
  }
  await p.close();
}
await b.close();
for (const r of rows) console.log(r.join('  '));
console.log(bad ? `FAIL: ${bad} section/viewport combinations do not fit` : 'ALL FIT');
process.exit(bad ? 1 : 0);
