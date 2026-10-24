import { json, meta, type Budget, type Dist, type World, type Textures } from './data';
import { fmt, fmtI } from './dom';

/**
 * Numbers inside the chapter text come from the same data files the modules read, not from the page's words:
 * <span data-fill="bud.median">24.8</span> keeps its written value only if the data cannot be loaded.
 */
export async function values(): Promise<Record<string, string>> {
  const [b, m, d] = await Promise.all([json<Budget>('budget.json'), meta('meadow_day'), json<Dist>('distance.json')]);
  const v: Record<string, string> = {};
  if (b?.frames?.length) {
    const c = b.frames.map((f) => f.cpu_ms).sort((x, y) => x - y);
    v['bud.median'] = fmt(c[Math.floor(c.length / 2)]); v['bud.max'] = fmt(c[c.length - 1]); v['bud.n'] = fmtI(c.length);
    const st = b.frames.map((x) => x.stream).sort((x, y) => x - y); v['bud.stream'] = fmt(st[Math.floor(st.length / 2)]);
    v['bud.over'] = fmtI(b.frames.filter((f) => f.frame_ms > (b.frame_budget_ms || 33.3) + 0.1).length);
  }
  if (m) {
    const k = m.counts, lat = k.ray_grid[0] * k.ray_grid[1];
    v['ray.traced'] = fmtI(k.rays); v['ray.lattice'] = fmtI(lat); v['ray.steps'] = fmtI(k.steps); v['ray.avg'] = fmt(k.steps / k.rays, 0); v['ray.pct'] = fmt((k.rays / lat) * 100, 0);
    v['ray.shadowed'] = fmtI(k.shadow_marches); v['ray.shadowed_rays'] = fmtI(k.shadowed_rays);
  }
  const s = (id: string) => d?.settings.find((x) => x.id === id)?.pico_still_draw_ms;
  if (s('far_on_d20')) { v['far.on'] = fmt(s('far_on_d20')!.median); v['far.p95'] = fmt(s('far_on_d20')!.p95); }
  if (s('far_on_d20') && s('far_off_d20')) v['far.diff'] = fmt(s('far_on_d20')!.median - s('far_off_d20')!.median);
  if (s('far_off_d20')) v['far.off'] = fmt(s('far_off_d20')!.median);
  if (s('gov_l0')) v['gov.l0'] = fmt(s('gov_l0')!.median);
  if (s('gov_l13')) v['gov.l13'] = fmt(s('gov_l13')!.median);
  const w = await json<World>('world.json'), tx = await json<Textures>('textures.json');
  if (w?.constants) v['world.bytes'] = fmtI(w.constants.WIN * w.constants.WIN * w.constants.WH);
  if (tx?.tiles?.length) v['tex.n'] = fmtI(tx.tiles.length);
  return v;
}

export async function fill() {
  const v = await values();
  document.querySelectorAll<HTMLElement>('[data-fill]').forEach((e) => { const t = v[e.dataset.fill!]; if (t) e.textContent = t; });
}
