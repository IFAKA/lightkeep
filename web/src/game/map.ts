import { json, type World } from '../lib/data';
import { loop, fitCanvas } from '../lib/dom';

const cum = (a: number[]) => { let s = 0; return a.map((v) => (s += v)); };
const css = (n: string) => getComputedStyle(document.documentElement).getPropertyValue(n).trim();

/**
 * "The world is made as you walk": the walk's video beside a top-down map of the same walk. The video is the clock
 * (frame n of world_walk.mp4 is tick n of world.json), so play, pause and the loop keep both in step.
 */
export default async function init() {
  const v = document.getElementById('walk-video') as HTMLVideoElement, cv = document.getElementById('walk-map') as HTMLCanvasElement;
  const read = document.getElementById('walk-read')!;
  const w = await json<World>('world.json');
  if (!w?.d_player_x100?.length) { cv.closest('figure')?.remove(); return; }
  const N = w.ticks, C = w.constants, WIN = C.WIN, FARB = C.FAR_C * C.FAR_S, HZ = w.tick_hz || 30;
  const px = cum(w.d_player_x100).map((x) => x / 100), pz = cum(w.d_player_z100).map((x) => x / 100);
  const hasYaw = !!w.d_yaw_mrad?.length, yaw = cum(w.d_yaw_mrad || []).map((x) => x / 1000);
  const ox = cum(w.d_window_ox), oz = cum(w.d_window_oz), fx = cum(w.d_far_cx0), fz = cum(w.d_far_cz0);
  const col = { made: css('--title'), far: css('--info'), text: css('--text'), muted: css('--muted') };
  const x = cv.getContext('2d')!;
  let cur = 0, drawn = -1;
  const draw = () => {
    const W = cv.width, H = cv.height; x.clearRect(0, 0, W, H); x.imageSmoothingEnabled = false;
    const span = 46, s = Math.min(W, H) / (span * 2), k = W / 900 + 0.5;
    const X = (bx: number) => W / 2 + (bx - px[cur]) * s, Z = (bz: number) => H / 2 + (bz - pz[cur]) * s;
    const gx = fx[cur] * C.FAR_S, gz = fz[cur] * C.FAR_S, madeFar = 1 - w.far_empty[cur] / (C.FAR_C * C.FAR_C);
    x.fillStyle = col.far; x.globalAlpha = 0.1 + 0.3 * madeFar; x.fillRect(X(gx), Z(gz), FARB * s, FARB * s); x.globalAlpha = 1;
    x.strokeStyle = col.far; x.lineWidth = 1; x.strokeRect(X(gx) + 0.5, Z(gz) + 0.5, FARB * s, FARB * s);
    const wx = ox[cur], wz = oz[cur];
    x.fillStyle = col.made; x.globalAlpha = 0.82;
    const mx0 = wx + w.cut_xlo[cur], mx1 = wx + WIN - w.cut_xhi[cur], mz0 = wz + w.cut_zlo[cur], mz1 = wz + WIN - w.cut_zhi[cur];
    x.fillRect(X(mx0), Z(mz0), Math.max(0, (mx1 - mx0) * s), Math.max(0, (mz1 - mz0) * s)); x.globalAlpha = 1;
    x.strokeStyle = col.made; x.lineWidth = 2; x.strokeRect(X(wx), Z(wz), WIN * s, WIN * s);
    if (hasYaw) {
      const a = Math.atan(w.half_width_tan_x1000[cur] / 1000), r = w.fog_end[cur] * s, yw = yaw[cur];
      x.beginPath(); x.moveTo(W / 2, H / 2); x.arc(W / 2, H / 2, r, yw - a, yw + a); x.closePath();
      x.fillStyle = col.text; x.globalAlpha = 0.4; x.fill(); x.globalAlpha = 1; x.strokeStyle = col.text; x.lineWidth = 1.5; x.stroke();
    }
    x.strokeStyle = col.muted; x.lineWidth = 1.5; x.setLineDash([6, 5]); x.beginPath(); x.arc(W / 2, H / 2, w.fog_end[cur] * s, 0, 7); x.stroke(); x.setLineDash([]);
    x.strokeStyle = col.text; x.lineWidth = 2 * k; x.beginPath();
    const a0 = Math.max(0, cur - 60); for (let i = a0; i <= cur; i++) i === a0 ? x.moveTo(X(px[i]), Z(pz[i])) : x.lineTo(X(px[i]), Z(pz[i]));
    x.stroke(); x.fillStyle = col.text; x.fillRect(W / 2 - 4 * k, H / 2 - 4 * k, 8 * k, 8 * k);
  };
  const set = (i: number) => {
    cur = Math.min(N - 1, Math.max(0, i)); if (cur === drawn) return; drawn = cur;
    read.textContent = `${w.window_percent_made[cur]}% made around you. Gold: made. Blue: far. Light: drawn.`;
    draw();
  };
  fitCanvas(cv, () => { drawn = -1; set(cur); });
  loop(cv, () => set(Math.round(v.currentTime * HZ)));
  set(0);
}
