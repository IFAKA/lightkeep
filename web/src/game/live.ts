import { json } from '../lib/data';
import { h, loop } from '../lib/dom';
import { sfx } from './audio';

interface Showreel { duration: number; chapters: { id: string; label: string; start: number; end: number }[] }
// the hour of the in-game day at the start and end of each chapter, from the clip's notes (DATA.md): the hour is swept 6.7 to 19.5
// in "Day to night"; Torchlight carries on from 19.5 (after dusk), the storm is at 23, the aurora at 1 (night); the far view sweeps from 1 to sunrise and on to noon, and the cave is at noon.
const HOURS: Record<string, [number, number]> = { shadows: [6.7, 6.7], daynight: [6.7, 19.5], torchlight: [19.5, 19.5], storm: [23, 23], aurora: [1, 1], farview: [1, 12], cave: [12, 12] };
const WORD = (hr: number) => (hr < 5 ? 'Night' : hr < 11 ? 'Morning' : hr < 15 ? 'Midday' : hr < 18 ? 'Afternoon' : hr < 19.2 ? 'Dusk' : 'Night');

const css = (n: string) => getComputedStyle(document.documentElement).getPropertyValue(n).trim();
const rgb = (hex: string): [number, number, number] => [1, 3, 5].map((i) => parseInt(hex.slice(i, i + 2), 16)) as [number, number, number];
const mix = (a: string, b: string, t: number) => { const A = rgb(a), B = rgb(b); return `rgb(${A.map((v, i) => Math.round(v + (B[i] - v) * t)).join(',')})`; };

/** The live section: the showreel, scene chips that follow it, a sun/moon dial driven by the clip's hour, and a pixel ambient glow of the picture behind. */
export default async function init() {
  const v = document.getElementById('live-video') as HTMLVideoElement;
  const sec = document.getElementById('live')!;
  const list = document.getElementById('live-chaps')!;
  const dial = document.getElementById('dial') as HTMLCanvasElement, word = document.getElementById('dial-word')!;
  const amb = document.getElementById('ambient') as HTMLCanvasElement;
  const sr = await json<Showreel>('clips/showreel.json');
  if (!sr?.chapters?.length) return;
  const chips = sr.chapters.map((c) => {
    const fill = h('i', { 'aria-hidden': 'true' });
    const b = h('button', { type: 'button', class: 'chap', 'aria-pressed': 'false' }, fill, h('span', { text: c.label }));
    b.addEventListener('click', () => {
      if (!v.src && v.dataset.src) { v.src = v.dataset.src; }
      v.currentTime = c.start; void v.play().catch(() => {}); sfx(c.id === 'torchlight' ? 'torch' : 'select');
    });
    list.append(h('li', {}, b));
    return { c, b, fill };
  });

  const DAY = css('--info'), DUSK = '#d98a6b', NIGHT = '#14142c', SUN = css('--title'), MOON = css('--muted'), GROUND = css('--stage'), EDGE = css('--edge');
  const dx = dial.getContext('2d')!;
  const stars = [[6, 4], [14, 8], [22, 3], [31, 7], [38, 4], [43, 9], [10, 12], [27, 11]];
  const drawDial = (hr: number) => {
    const W = 48, H = 28, hz = 21;
    const sun = hr >= 6 && hr <= 18, t = sun ? (hr - 6) / 12 : (((hr < 6 ? hr + 24 : hr) - 18) / 12);
    const alt = sun ? Math.sin(Math.PI * t) : -1;
    const day = Math.min(1, Math.max(0, (alt + 0.05) / 0.45));
    const sky = day > 0.5 ? mix(DUSK, DAY, (day - 0.5) * 2) : mix(NIGHT, DUSK, day * 2);
    dx.clearRect(0, 0, W, H);
    dx.fillStyle = sky; dx.fillRect(1, 1, W - 2, hz - 1);
    if (day < 0.6) { dx.fillStyle = MOON; stars.forEach(([x, y]) => dx.fillRect(x, y, 1, 1)); }
    dx.fillStyle = GROUND; dx.fillRect(1, hz, W - 2, H - hz - 1);
    dx.fillStyle = EDGE; dx.fillRect(1, hz, W - 2, 1);
    const x = Math.round(4 + t * 40), y = Math.round(hz - 2 - Math.sin(Math.PI * Math.min(1, Math.max(0, t))) * 16);
    dx.fillStyle = sun ? SUN : MOON; dx.fillRect(x - 2, y - 1, 5, 3); dx.fillRect(x - 1, y - 2, 3, 5);
    if (!sun) { dx.fillStyle = sky; dx.fillRect(x + 1, y - 1, 2, 2); }
    dx.fillStyle = EDGE; dx.fillRect(0, 0, W, 1); dx.fillRect(0, H - 1, W, 1); dx.fillRect(0, 0, 1, H); dx.fillRect(W - 1, 0, 1, H);
  };
  let active = -1, lastHr = -1, lastWord = '';
  const follow = () => {
    const t = v.currentTime;
    let k = sr.chapters.findIndex((c) => t >= c.start && t < c.end); if (k < 0) k = sr.chapters.length - 1;
    const c = sr.chapters[k], f = Math.min(1, Math.max(0, (t - c.start) / Math.max(0.01, c.end - c.start)));
    if (k !== active) { active = k; chips.forEach((x, i) => x.b.setAttribute('aria-pressed', String(i === k))); }
    chips.forEach((x, i) => { x.fill.style.transform = i === k ? `scaleX(${f})` : 'scaleX(0)'; });
    const [a, b] = HOURS[c.id] ?? [12, 12];
    const hr = Math.round((a + (b - a) * f) * 4) / 4;   // quarter hours: the dial moves in steps
    if (hr !== lastHr) { lastHr = hr; drawDial(hr); }
    const w = WORD(hr); if (w !== lastWord) { lastWord = w; word.textContent = w; }
  };
  follow(); v.addEventListener('seeked', follow);
  const ax = amb.getContext('2d')!;
  let n = 0;
  loop(sec, () => {
    follow();
    if (!v.paused && v.readyState >= 2 && (n++ % 4 === 0)) { try { ax.drawImage(v, 0, 0, amb.width, amb.height); } catch { /* the glow is optional */ } }
  });
}
