// Fails the production build when any placeholder data would ship (unless ALLOW_PLACEHOLDER=1).
import { readdirSync, readFileSync, existsSync, statSync } from 'node:fs';
import { join, dirname } from 'node:path';
import { fileURLToPath } from 'node:url';
const pub = join(dirname(fileURLToPath(import.meta.url)), '..', 'public');
const bad = [];
const walk = (d) => { for (const n of readdirSync(d)) { const p = join(d, n); if (statSync(p).isDirectory()) walk(p); else if (n.endsWith('.json') && /"placeholder"\s*:\s*true/.test(readFileSync(p, 'utf8').slice(0, 4000))) bad.push(p); } };
if (existsSync(join(pub, 'data'))) walk(join(pub, 'data'));
if (existsSync(join(pub, 'og.placeholder'))) bad.push(join(pub, 'og.placeholder') + ' (og.png was made from placeholder data)');
if (bad.length && process.env.ALLOW_PLACEHOLDER !== '1') {
  console.error('\nBUILD REFUSED: placeholder data present (fake data must never ship):\n  ' + bad.join('\n  ') + '\nDrop real captures in public/data, or set ALLOW_PLACEHOLDER=1 for a local preview.\n');
  process.exit(1);
}
if (bad.length) console.warn(`WARNING: building WITH ${bad.length} placeholder file(s) (ALLOW_PLACEHOLDER=1)`);
