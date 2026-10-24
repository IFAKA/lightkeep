// One-viewport check: every section, at its anchor, shows heading + visual + control inside the viewport, below the bar.
// Usage: node scripts/fit.mjs [baseurl] [outdir]   (needs a running preview; tests both pages, / and /how, and writes PNGs of each section at each size)
// Page 1: every section is one viewport. Page 2 (chapters): one viewport on a wide screen; on a narrow one a chapter may be taller, but then each
// part (heading, answer, picture, control) is scrolled to and must sit between the bar and the bottom edge, and nothing may overlap.
import { chromium } from 'playwright';
import { mkdirSync } from 'node:fs';
const [base = 'http://localhost:4793', out = '/tmp/fit'] = process.argv.slice(2);
mkdirSync(out, { recursive: true });
const SIZES = [[1440, 800], [1280, 720], [1920, 1080], [390, 844]];
const PAGES = [
  { path: '/', tag: 'game', ids: ['top', 'believe', 'world', 'clips', 'far', 'do', 'mid', 'limits', 'notify'], chapters: false },
  { path: '/how', tag: 'how', ids: ['top', ...Array.from({ length: 10 }, (_, i) => 'c' + (i + 1)), 'recap', 'notify'], chapters: true },
];
// what must be fully visible, per section: heading, the visual, the control
const PARTS = {
  top: { head: 'h1', vis: '.fit', ctl: '.acts' },
  clips: { head: 'h2', vis: '.fit', ctl: '.ctl-row' },
  world: { head: 'h2', vis: '.pair', ctl: '.ctl-row' },
  believe: { head: 'h2', vis: '.fit', ctl: '.bigstats' },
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
const VISSEL = '.stage .fit, .stage .pair, .stage .ladwrap, .stage .limits, .stage .six, .stage canvas';
const CHAP = (ctl) => ({ head: 'h2', say: '.ans', cost: '.cost', vis: VISSEL, ctl });
const HOW = {
  top: { head: 'h1', vis: '.acts', ctl: '.cta' },
  c1: CHAP('input[type=range]'), c2: CHAP('input[type=range]'), c3: CHAP('input[type=range]'), c4: CHAP('input[type=range]'), c5: CHAP('input[type=range]'),
  c6: CHAP('input[type=range]'), c7: CHAP('.chip, .scenecards button'), c8: CHAP('input[type=range]'), c9: CHAP('input[type=range]'), c10: CHAP('summary'),
  recap: { head: 'h2', vis: '.six', ctl: '.six' },
  notify: PARTS.notify,
};
const b = await chromium.launch({ args: ['--use-gl=angle', '--use-angle=swiftshader', '--enable-unsafe-swiftshader', '--ignore-gpu-blocklist'] });
const rows = []; let bad = 0;
for (const pg of PAGES) for (const [W, H] of SIZES) {
  const IDS = pg.ids, parts = pg.chapters ? HOW : PARTS, url = base.replace(/\/$/, '') + pg.path;
  const p = await b.newPage({ viewport: { width: W, height: H }, deviceScaleFactor: 1 });
  p.on('pageerror', (e) => console.log(`PAGEERROR ${W}x${H} ${e.message}`));
  await p.goto(url, { waitUntil: 'networkidle' });
  await p.addStyleTag({ content: 'html{scroll-behavior:auto!important}' });
  // walk the page once so every lazy module mounts
  for (const id of IDS) { await p.evaluate((i) => document.getElementById(i)?.scrollIntoView(), id); await p.waitForTimeout(500); }
  await p.waitForTimeout(800);
  for (const id of IDS) {
    const vis = await p.evaluate((i) => { const e = document.getElementById(i); return !!e && !e.hidden; }, id);
    if (!vis) { rows.push([pg.tag + ':' + id, `${W}x${H}`, 'hidden']); bad++; continue; }
    await p.evaluate((i) => window.scrollTo(0, document.getElementById(i).offsetTop), id);
    await p.waitForTimeout(700);
    const tall = await p.evaluate(([i, ch]) => ch && document.getElementById(i).getBoundingClientRect().height > innerHeight + 1, [id, pg.chapters]);
    // one viewport (or, on a narrow screen, a tall chapter): every part must sit between the bar and the bottom edge, once scrolled to
    const r = await p.evaluate(async ([i, parts, tall]) => {
      const s = document.getElementById(i), bar = document.getElementById('bar').getBoundingClientRect().bottom, vw = innerWidth, vh = innerHeight;
      const res = { fails: [] }, rects = {};
      const settle = () => new Promise((r) => setTimeout(r, 120));
      for (const [k, sel] of Object.entries(parts)) {
        const els = [...s.querySelectorAll(sel)].filter((e) => e.getClientRects().length);
        if (!els.length) { res.fails.push(`${k}:missing(${sel})`); continue; }
        const e = els[0];
        if (tall) { e.scrollIntoView({ block: 'center' }); await settle(); }
        const q = e.getBoundingClientRect();
        rects[k] = { x: q.left, y: q.top + scrollY, w: q.width, h: q.height };
        const taller = tall && q.height > vh - bar; if (!taller && (q.top < bar - 1 || q.bottom > vh + 1) || q.left < -1 || q.right > vw + 1) res.fails.push(`${k}:out(${Math.round(q.top)}..${Math.round(q.bottom)} of ${bar}..${vh})`);
        if (q.width < 4 || q.height < 4) res.fails.push(`${k}:empty`);
      }
      // no two parts may overlap (heading, answer, cost, picture)
      const ks = Object.keys(rects).filter((k) => k !== 'ctl');
      for (let a = 0; a < ks.length; a++) for (let b = a + 1; b < ks.length; b++) {
        const A = rects[ks[a]], B = rects[ks[b]];
        if (A.x + 2 < B.x + B.w && B.x + 2 < A.x + A.w && A.y + 2 < B.y + B.h && B.y + 2 < A.y + A.h) res.fails.push(`overlap:${ks[a]}/${ks[b]}`);
      }
      if (!tall) {
        // nothing interactive may be cut by the bar or the bottom edge
        for (const e of s.querySelectorAll('button,a.cta,input,canvas.px,.fit')) {
          if (!e.getClientRects().length || e.closest('.more-in') || e.closest('[hidden]')) continue;
          const q = e.getBoundingClientRect();
          if (q.height > 0 && (q.top < bar - 1 || q.bottom > vh + 1)) { res.fails.push(`cut:${e.tagName.toLowerCase()}.${(e.className || '').toString().split(' ')[0]}(${Math.round(q.top)}..${Math.round(q.bottom)})`); break; }
        }
        const say = s.querySelector('.say'); if (say && say.scrollHeight > say.clientHeight + 1) res.fails.push(`say-scrolls(${say.scrollHeight}>${say.clientHeight})`);
        if (s.getBoundingClientRect().height > vh + 1) res.fails.push(`section>${vh}`);
      }
      if (document.documentElement.scrollWidth > vw) res.fails.push('h-overflow');
      return res;
    }, [id, parts[id], tall]);
    const shot = `${out}/${pg.tag}-${W}x${H}-${id}.png`;
    if (tall) await p.locator('#' + id).screenshot({ path: shot }); else await p.screenshot({ path: shot });
    rows.push([pg.tag + ':' + id, `${W}x${H}`, (tall ? '[tall] ' : '') + (r.fails.length ? 'NO ' + r.fails.join(' ') : 'yes')]);
    if (r.fails.length) bad++;
  }
  await p.close();
}
await b.close();
for (const r of rows) console.log(r.join('  '));
console.log(bad ? `FAIL: ${bad} section/viewport combinations do not fit` : 'ALL FIT');
process.exit(bad ? 1 : 0);
