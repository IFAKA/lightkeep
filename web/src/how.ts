// Entry of /how: a guided lesson. Each question is four stages shown in place (picture, guess, try it, in plain words),
// a progress rail in the bar (memory only, nothing stored), six flashcards at the end. Keys reach every action.
import './style.css';
import './how.css';
import { NAME, mailto } from './config';
import { h, reduced } from './lib/dom';
import { fill, values } from './lib/fill';
import { CHAPTERS, type V } from './how/chapters';
import { picture } from './how/pics';
import { play, setSound, soundOn } from './how/sfx';

document.documentElement.classList.add('js');
document.querySelectorAll('[data-brand]').forEach((e) => (e.textContent = NAME));
document.querySelectorAll<HTMLAnchorElement>('[data-mailto]').forEach((a) => { a.href = mailto(); });
document.getElementById('notify-form')?.addEventListener('submit', (e) => {
  e.preventDefault();
  location.href = mailto((document.getElementById('notify-email') as HTMLInputElement).value.trim() || undefined);
});

type Init = (stage: HTMLElement) => Promise<boolean | void>;
const loaders: Record<string, () => Promise<{ default: Init }>> = {
  budget: () => import('./modules/budget'), teardown: () => import('./modules/teardown'), world: () => import('./modules/world'),
  far: () => import('./modules/far'), fovea: () => import('./modules/fovea'), ending: () => import('./modules/ending'), dirty: () => import('./modules/dirty'),
  textures: () => import('./modules/textures'), ray: () => import('./modules/ray'), gov: () => import('./modules/gov'), proof: () => import('./modules/proof'),
};

const TABS = ['Picture', 'Guess', 'Try it', 'In plain words'];
const NEXT = ['Next: guess', 'Next: try it', 'Next: in plain words', 'Next question'];
const smooth = () => (reduced() ? 'auto' : 'smooth') as ScrollBehavior;
let vals: V = {};

/* ---- progress (in memory only) ---- */
const seen = new Set<number>(), answered = new Set<number>(), done = new Set<number>();
const pips: HTMLAnchorElement[] = [];
const railT = document.getElementById('rail-t')!;
const pipList = document.getElementById('pips')!;
for (let i = 1; i <= 11; i++) {
  const a = h('a', { href: '#c' + i, 'aria-label': `Question ${i}`, title: `Question ${i}` }, h('i'));
  pipList.append(h('li', {}, a)); pips.push(a);
}
function rail(cur: number) {
  const known = new Set([...answered, ...done]);
  pips.forEach((a, k) => {
    const n = k + 1;
    a.classList.toggle('known', known.has(n)); a.classList.toggle('seen', !known.has(n) && seen.has(n));
    if (n === cur) a.setAttribute('aria-current', 'step'); else a.removeAttribute('aria-current');
  });
  railT.innerHTML = `You know <b>${known.size}</b> of 11`;
}

/* ---- the lessons ---- */
interface Lesson { sec: HTMLElement; n: number; stage: number; tabs: HTMLButtonElement[]; show: (k: number) => void; pick: (i: number) => void; next: () => void; back: () => void }
const lessons: Lesson[] = [];
const sections = [...document.querySelectorAll<HTMLElement>('main>section, footer#notify')];
let cur = 0; // index into sections

function build(sec: HTMLElement): Lesson {
  const n = +sec.dataset.n!, ch = CHAPTERS[n - 1], src = sec.querySelector<HTMLElement>('.src')!;
  const plain = src.querySelector('.plain')!, remember = src.querySelector('.remember')!, cost = src.querySelector('.cost')!, more = src.querySelector('.more');

  // 1 picture
  const pic = picture(ch.pic);
  const s1 = h('div', { class: 'st st1' }, h('div', { class: 'picwrap' }, pic.el), h('p', { class: 'pic-cap', text: ch.caption }));

  // 2 guess
  const opts = ch.guess.opts(vals);
  const reveal = h('div', { class: 'reveal', role: 'status', 'aria-live': 'polite' });
  const optBtns = opts.map((t, i) => {
    const b = h('button', { class: 'opt', type: 'button', 'data-i': i }, h('kbd', { text: String(i + 1) }), h('span', { text: t })) as HTMLButtonElement;
    b.addEventListener('click', () => pick(i)); return b;
  });
  const s2 = h('div', { class: 'st st2' }, h('div', { class: 'guess' }, h('p', { class: 'lbl', text: 'Guess first. No score.' }), h('p', { class: 'q', text: ch.guess.q }), h('div', { class: 'opts', role: 'group', 'aria-label': 'Answers' }, ...optBtns), reveal));
  let chosen = -1;
  function pick(i: number) {
    if (chosen >= 0 || i < 0 || i >= opts.length) return;
    chosen = i; const ok = i === ch.guess.right;
    optBtns.forEach((b, k) => { b.disabled = true; b.classList.toggle('right', k === ch.guess.right); b.classList.toggle('wrong', k === i && !ok); b.classList.toggle('dim', k !== i && k !== ch.guess.right); });
    reveal.innerHTML = '';
    reveal.append(h('p', { class: 'react ' + (ok ? 'ok' : 'no'), text: ok ? 'Yes, you called it.' : 'Not this time, and that is fine.' }), h('p', { class: 'why', text: ch.guess.why(vals) }));
    play(ok ? 'right' : 'wrong'); answered.add(n); rail(n);
  }

  // 3 try it
  const demo = h('div', { class: 'demo' });
  const stageEl = h('div', { class: 'stage' }); if (sec.dataset.passes) stageEl.dataset.passes = sec.dataset.passes;
  demo.append(stageEl);
  const stepLbl = h('span', { class: 'stepno' }), stepTxt = h('span', { class: 'steptxt' });
  const bPrev = h('button', { class: 'chip', type: 'button', text: 'Back step', 'aria-label': 'Previous step' }) as HTMLButtonElement;
  const bNext = h('button', { class: 'chip', type: 'button', text: 'Next step', 'aria-label': 'Next step' }) as HTMLButtonElement;
  const narr = h('div', { class: 'narr', role: 'status', 'aria-live': 'polite' }, stepLbl, stepTxt, h('span', { class: 'narr-b' }, bPrev, bNext));
  const s3 = h('div', { class: 'st st3' }, narr, demo);
  let step = 0, armed: number | undefined, mounted = false;
  const last = ch.steps.length - 1;
  function go(k: number) {
    step = Math.max(0, Math.min(last, k)); clearTimeout(armed); armed = undefined;
    stageEl.querySelectorAll('.nudge').forEach((e) => e.classList.remove('nudge'));
    stepLbl.textContent = `Step ${step + 1} of ${last + 1}`; stepTxt.textContent = ch.steps[step].say;
    bPrev.disabled = step === 0; bNext.disabled = step === last;
    const nd = ch.steps[step].nudge; if (nd && mounted) stageEl.querySelector(nd)?.classList.add('nudge');
  }
  bPrev.addEventListener('click', () => { play('pick'); go(step - 1); });
  bNext.addEventListener('click', () => { play('pick'); go(step + 1); });
  const touched = () => { if (armed !== undefined || step >= last || !ch.steps[step].nudge) return; const at = step; armed = window.setTimeout(() => { armed = undefined; if (step === at) go(step + 1); }, 900); };
  for (const ev of ['input', 'click', 'pointerdown']) demo.addEventListener(ev, touched);
  async function mount() {
    if (mounted) return; mounted = true;
    try { const m = await loaders[sec.dataset.mod!](); const ok = await m.default(stageEl); if (ok === false) throw new Error('no data'); }
    catch (e) { console.info(`[${sec.id}] demo hidden:`, (e as Error).message); stageEl.replaceChildren(h('p', { class: 'cap', text: 'This demo needs data files that are not here.' })); }
    go(step);
  }

  // 4 in plain words
  const s4 = h('div', { class: 'st st4' }, h('div', { class: 'plain-box' }, h('p', { class: 'lbl', text: 'In plain words' }), plain), h('div', { class: 'after' }, remember, cost, ...(more ? [more] : [])));
  src.remove();

  // chrome
  const tabs = TABS.map((t, i) => h('button', { class: 'tab', type: 'button', role: 'tab', 'data-s': i + 1, 'aria-selected': 'false', id: `${sec.id}-t${i + 1}` }, h('b', { text: String(i + 1) }), h('span', { text: t })) as HTMLButtonElement);
  const tabRow = h('div', { class: 'tabs', role: 'tablist', 'aria-label': 'Stages of this question' }, ...tabs);
  const panel = h('div', { class: 'panel' }, s1, s2, s3, s4);
  [s1, s2, s3, s4].forEach((s, i) => { s.setAttribute('role', 'tabpanel'); s.setAttribute('aria-labelledby', `${sec.id}-t${i + 1}`); });
  const bBack = h('button', { class: 'chip', type: 'button', text: 'Back' }) as HTMLButtonElement;
  const bFwd = h('button', { class: 'cta nextbtn', type: 'button' }) as HTMLButtonElement;
  const foot = h('div', { class: 'lnav' }, bBack, h('span', { class: 'hint', text: 'N next · B back' }), bFwd);
  sec.append(tabRow, panel, foot);

  const L: Lesson = { sec, n, stage: 1, tabs, show, pick, next, back };
  function show(k: number) {
    L.stage = k;
    [s1, s2, s3, s4].forEach((s, i) => { s.hidden = i + 1 !== k; });
    tabs.forEach((t, i) => t.setAttribute('aria-selected', String(i + 1 === k)));
    bBack.disabled = k === 1; bFwd.textContent = n === 11 && k === 4 ? 'Explain it back' : NEXT[k - 1];
    if (k === 1) pic.redraw();
    if (k === 3) void mount().then(() => go(step));
    if (k === 4) { done.add(n); rail(n); }
    if (k === 2 && chosen < 0) optBtns[0].focus({ preventScroll: true });
  }
  function next() { if (L.stage < 4) { play('next'); show(L.stage + 1); } else { play('next'); goTo(Math.min(sections.length - 1, sections.indexOf(sec) + 1)); } }
  function back() { if (L.stage > 1) { play('pick'); show(L.stage - 1); } }
  tabs.forEach((t, i) => t.addEventListener('click', () => { play('pick'); show(i + 1); }));
  bFwd.addEventListener('click', next); bBack.addEventListener('click', back);
  show(1); go(0);
  return L;
}

/* ---- movement ---- */
function goTo(i: number) {
  i = Math.max(0, Math.min(sections.length - 1, i));
  sections[i].scrollIntoView({ behavior: smooth(), block: 'start' });
  history.replaceState(null, '', '#' + sections[i].id);
}
const byId = (id: string) => sections.findIndex((s) => s.id === id);
document.querySelectorAll<HTMLAnchorElement>('a[href^="#"]').forEach((a) => a.addEventListener('click', (e) => {
  const i = byId(a.getAttribute('href')!.slice(1)); if (i < 0) return;
  e.preventDefault(); goTo(i);
}));
const io = new IntersectionObserver((es) => {
  for (const e of es) if (e.isIntersecting) {
    cur = sections.indexOf(e.target as HTMLElement);
    const l = lessons.find((x) => x.sec === e.target); const n = l ? l.n : 0;
    if (n) seen.add(n);
    rail(n);
  }
}, { threshold: 0.55 });

/* ---- flashcards ---- */
function cards() {
  const btns = [...document.querySelectorAll<HTMLButtonElement>('.card')], out = document.getElementById('flipped')!;
  const flipped = new Set<number>();
  const flip = (b: HTMLButtonElement) => {
    const on = b.getAttribute('aria-pressed') !== 'true'; b.setAttribute('aria-pressed', String(on)); b.classList.toggle('flipped', on); play('flip');
    const i = btns.indexOf(b); if (on) flipped.add(i); else flipped.delete(i);
    out.textContent = flipped.size === btns.length ? 'All six flipped' : `Flipped ${flipped.size} of ${btns.length}`;
  };
  btns.forEach((b) => b.addEventListener('click', () => flip(b)));
  return () => { const b = btns.find((x) => x.getAttribute('aria-pressed') !== 'true') ?? btns[0]; flip(b); b.focus({ preventScroll: true }); };
}
const flipNext = cards();

/* ---- keys ---- */
addEventListener('keydown', (e) => {
  if (e.ctrlKey || e.metaKey || e.altKey) return;
  const t = e.target as HTMLElement, tag = t.tagName;
  if (tag === 'TEXTAREA' || tag === 'SELECT' || (tag === 'INPUT' && (t as HTMLInputElement).type !== 'range' && (t as HTMLInputElement).type !== 'button')) return;
  const sec = sections[cur], les = lessons.find((l) => l.sec === sec), inDemo = !!t.closest('.demo');
  const k = e.key;
  if (k === 'ArrowRight' || k === 'ArrowLeft') {
    if (tag === 'INPUT' || inDemo) return;
    e.preventDefault(); goTo(cur + (k === 'ArrowRight' ? 1 : -1)); return;
  }
  if (inDemo && tag !== 'BUTTON') return;
  if (les && (k === '1' || k === '2' || k === '3') && les.stage === 2 && !inDemo) { e.preventDefault(); les.pick(+k - 1); return; }
  if (les && (k === 'n' || k === 'N')) { e.preventDefault(); les.next(); return; }
  if (les && (k === 'b' || k === 'B')) { e.preventDefault(); les.back(); return; }
  if (k === ' ' && sec.id === 'recap' && tag !== 'BUTTON' && tag !== 'A') { e.preventDefault(); flipNext(); return; }
  if (k === 'm' || k === 'M') void toggleSound();
});

/* ---- sound toggle ---- */
const snd = document.getElementById('snd') as HTMLButtonElement;
async function toggleSound() {
  const want = !soundOn(), files = await setSound(want);
  snd.setAttribute('aria-pressed', String(want));
  snd.textContent = want ? (files ? 'Sound: on' : 'Sound: on, no files') : 'Sound: off';
  snd.title = want && !files ? 'The sound files are not shipped yet; nothing will play.' : 'Tiny interface sounds. Off by default.';
  if (want) play('pick');
}
snd.addEventListener('click', () => void toggleSound());

/* ---- start ---- */
(async () => {
  vals = await values();
  void fill();
  for (const sec of document.querySelectorAll<HTMLElement>('.lesson')) lessons.push(build(sec));
  sections.forEach((s) => io.observe(s));
  rail(0);
  const hash = location.hash.slice(1); if (hash && byId(hash) >= 0) setTimeout(() => sections[byId(hash)].scrollIntoView(), 50);
  // the notify footer's backdrop
  const foot = document.getElementById('notify')!;
  new IntersectionObserver(async (es, o) => { if (es[0].isIntersecting) { o.disconnect(); try { await (await loaders.ending()).default(foot); } catch { /* backdrop is optional */ } } }, { rootMargin: '300px 0px' }).observe(foot);
})();
