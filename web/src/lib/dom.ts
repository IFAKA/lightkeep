export function h<K extends keyof HTMLElementTagNameMap>(tag: K, attrs: Record<string, string | number | boolean | undefined> = {}, ...kids: (Node | string | null | undefined)[]): HTMLElementTagNameMap[K] {
  const e = document.createElement(tag);
  for (const [k, v] of Object.entries(attrs)) {
    if (v === undefined || v === false) continue;
    if (k === 'class') e.className = String(v); else if (k === 'text') e.textContent = String(v); else e.setAttribute(k, v === true ? '' : String(v));
  }
  for (const k of kids) if (k != null) e.append(k);
  return e;
}
export const reduced = () => matchMedia('(prefers-reduced-motion: reduce)').matches;
export const clamp = (v: number, a: number, b: number) => Math.min(b, Math.max(a, v));
export const fmt = (n: number, d = 1) => n.toLocaleString('en-US', { minimumFractionDigits: d, maximumFractionDigits: d });
export const fmtI = (n: number) => Math.round(n).toLocaleString('en-US');

/** Calls cb(true/false) as the element enters/leaves the viewport (use it to pause rAF loops and video). */
export function whenVisible(el: Element, cb: (v: boolean) => void, margin = '0px') {
  const io = new IntersectionObserver((es) => cb(es[es.length - 1].isIntersecting), { rootMargin: margin });
  io.observe(el);
  return () => io.disconnect();
}

/** rAF loop that only runs while its element is visible and the tab is shown. */
export function loop(el: Element, fn: (t: number, dt: number) => void) {
  let vis = false, id = 0, last = 0;
  const tick = (t: number) => { fn(t, Math.min(100, t - last)); last = t; id = requestAnimationFrame(tick); };
  const sync = () => {
    const run = vis && !document.hidden;
    if (run && !id) { last = performance.now(); id = requestAnimationFrame(tick); } else if (!run && id) { cancelAnimationFrame(id); id = 0; }
  };
  whenVisible(el, (v) => { vis = v; sync(); });
  document.addEventListener('visibilitychange', sync);
}

/** Element that holds a canvas sized to its box x devicePixelRatio. */
export function fitCanvas(c: HTMLCanvasElement, onResize: () => void) {
  const set = () => {
    const r = c.getBoundingClientRect(), dpr = Math.min(2, devicePixelRatio || 1);
    const w = Math.max(1, Math.round(r.width * dpr)), hh = Math.max(1, Math.round(r.height * dpr));
    if (c.width !== w || c.height !== hh) { c.width = w; c.height = hh; }
    onResize();
  };
  new ResizeObserver(set).observe(c); set();
}
export const css = (n: string) => getComputedStyle(document.documentElement).getPropertyValue(n).trim();
export const hexOf = (c: number[]) => '#' + c.map((v) => Math.round(v).toString(16).padStart(2, '0')).join('');

/** A picture box that scales to the room it is given: .vis fills its grid cell, .fit is the largest box of aspect ratio `ar` inside it. */
export function fit(ar: number, ...kids: (Node | null | undefined)[]): { vis: HTMLDivElement; box: HTMLDivElement } {
  const box = h('div', { class: 'fit', style: `--ar:${ar}` }, ...kids);
  return { vis: h('div', { class: 'vis' }, box), box };
}

/** Closed-by-default disclosure for the long notes and honesty statements. Strings become paragraphs; arrays of strings become a list. */
export function more(...items: (string | string[] | Node | null | undefined)[]): HTMLDetailsElement {
  const body = h('div', { class: 'more-in' });
  for (const it of items) {
    if (it == null) continue;
    if (typeof it === 'string') body.append(h('p', { text: it }));
    else if (Array.isArray(it)) body.append(h('ul', {}, ...it.map((t) => h('li', { text: t }))));
    else body.append(it);
  }
  return h('details', { class: 'more' }, h('summary', { text: 'Details' }), body);
}

/** True when `path` (under /data) exists and is the given kind (checked by HEAD; a missing file on a host with an SPA fallback returns html). */
export async function hasFile(url: string, kind: 'video' | 'json'): Promise<boolean> {
  try {
    const r = await fetch(url, { method: 'HEAD' });
    const ct = r.headers.get('content-type') ?? '';
    return r.ok && (kind === 'video' ? ct.startsWith('video') || /\.mp4$/.test(url) && !ct.includes('html') : !ct.includes('html'));
  } catch { return false; }
}
