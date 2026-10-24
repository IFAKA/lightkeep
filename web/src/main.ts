import './style.css';
import { NAME, mailto } from './config';
import { reduced } from './lib/dom';

document.documentElement.classList.add('js');
document.querySelectorAll('[data-brand]').forEach((e) => (e.textContent = NAME));
document.querySelectorAll<HTMLAnchorElement>('[data-mailto]').forEach((a) => { a.href = mailto(); });
document.querySelectorAll<HTMLElement>('[data-mailto-text]').forEach((e) => (e.textContent = 'facundoarenas29@gmail.com'));

const form = document.getElementById('notify-form') as HTMLFormElement | null;
form?.addEventListener('submit', (e) => {
  e.preventDefault();
  const v = (document.getElementById('notify-email') as HTMLInputElement).value.trim();
  location.href = mailto(v || undefined);
});

type Init = (stage: HTMLElement) => Promise<boolean | void>;
const loaders: Record<string, () => Promise<{ default: Init }>> = {
  hero: () => import('./modules/hero'),
  clips: () => import('./modules/clips'),
  budget: () => import('./modules/budget'),
  teardown: () => import('./modules/teardown'),
  world: () => import('./modules/world'),
  far: () => import('./modules/far'),
  do: () => import('./modules/do'),
  ending: () => import('./modules/ending'),
  dirty: () => import('./modules/dirty'),
  textures: () => import('./modules/textures'),
  ray: () => import('./modules/ray'),
  gov: () => import('./modules/gov'),
  proof: () => import('./modules/proof'),
};

const nav = document.getElementById('nav')!;
const navItem = new Map<string, HTMLElement>();
const sections = [...document.querySelectorAll<HTMLElement>('[data-mod]')];
// the nav follows the journey: a section with data-nav owns an item, one with data-nav-as belongs to that owner's item
for (const s of document.querySelectorAll<HTMLElement>('[data-nav]')) {
  const li = document.createElement('li');
  const a = document.createElement('a'); a.href = '#' + s.id; a.textContent = s.dataset.nav!;
  li.append(a); nav.append(li); navItem.set(s.id, li);
}
// links to the other page, kept in a <template> so the same nav code serves both pages
const extra = document.getElementById('nav-extra') as HTMLTemplateElement | null;
if (extra) nav.append(extra.content.cloneNode(true));
if (document.querySelector('[data-fill]')) void import('./lib/fill').then((f) => f.fill());
const owner = (s: HTMLElement) => s.dataset.navAs ?? s.id;

let refresh: (() => void) | undefined;
const state = new Map<string, 'loading' | 'ready' | 'hidden'>();
async function mount(s: HTMLElement) {
  const id = s.dataset.mod!, key = s.id;
  if (state.has(key)) return;
  state.set(key, 'loading');
  const stage = (s.matches('.hero,.foot') ? s : s.querySelector<HTMLElement>('.stage'))!;
  try {
    const mod = await loaders[id]();
    const ok = await mod.default(stage);
    if (ok === false) throw new Error('no data');
    state.set(key, 'ready');
    refresh?.();
  } catch (e) {
    console.info(`[${id}] hidden:`, (e as Error).message);
    state.set(key, 'hidden');
    s.hidden = true; if (!s.dataset.navAs) navItem.get(s.id)?.remove();
  }
}
const io = new IntersectionObserver((es) => { for (const e of es) if (e.isIntersecting) { io.unobserve(e.target); void mount(e.target as HTMLElement); } }, { rootMargin: '300px 0px' });
void mount(sections[0]);
const later = (f: () => void) => { const go = () => ('requestIdleCallback' in window ? (window as any).requestIdleCallback(f, { timeout: 2500 }) : setTimeout(f, 800)); if (document.readyState === 'complete') setTimeout(go, 400); else addEventListener('load', () => setTimeout(go, 400), { once: true }); };
later(() => sections.slice(1).forEach((s) => io.observe(s)));

later(async () => {
  const [{ gsap }, { ScrollTrigger }, { default: Lenis }] = await Promise.all([import('gsap'), import('gsap/ScrollTrigger'), import('lenis')]);
  // scroll motion: transform/opacity only, one ease, one duration scale
  gsap.registerPlugin(ScrollTrigger);
  if (!reduced()) {
    const lenis = new Lenis({ duration: 1.0, easing: (t) => 1 - Math.pow(1 - t, 3) });
    lenis.on('scroll', ScrollTrigger.update);
    gsap.ticker.add((t) => lenis.raf(t * 1000));
    gsap.ticker.lagSmoothing(0);
    document.querySelectorAll<HTMLAnchorElement>('a[href^="#"]').forEach((a) => a.addEventListener('click', (e) => {
      const t = document.querySelector<HTMLElement>(a.getAttribute('href')!);
      if (t) { e.preventDefault(); lenis.scrollTo(t, { offset: 0 }); history.replaceState(null, '', a.getAttribute('href')); }
    }));
    document.querySelectorAll('.mh,.ch-h').forEach((el) => {
      gsap.from(el, { opacity: 0, y: 18, duration: 0.4, ease: 'steps(4)', scrollTrigger: { trigger: el, start: 'top 88%', once: true } });
    });
  }
  gsap.to('#progress', { scaleX: 1, ease: 'none', scrollTrigger: { start: 0, end: 'max', scrub: 0.2 } });
  const active = new Set<HTMLElement>();
  const mark = () => { const on = new Set([...active].map(owner)); navItem.forEach((li, id) => { const a = li.firstElementChild!; if (on.has(id)) a.setAttribute('aria-current', 'true'); else a.removeAttribute('aria-current'); }); };
  document.querySelectorAll<HTMLElement>('main>section,footer.foot').forEach((s) => ScrollTrigger.create({ trigger: s, start: 'top 45%', end: 'bottom 45%', onToggle: (self) => { if (self.isActive) active.add(s); else active.delete(s); mark(); } }));
  refresh = () => ScrollTrigger.refresh();
});
