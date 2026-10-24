import { FACTS } from '../config';
import { json, type Dist } from '../lib/data';
import { h, loop, fmt, reduced, clamp } from '../lib/dom';
import * as T from 'three';

export default async function init(stage: HTMLElement) {
  const d = await json<Dist>('distance.json');
  if (!d?.settings?.length) return false;
  const set = [...d.settings].sort((a, b) => a.view_blocks - b.view_blocks);
  const NEAR = d.near_blocks ?? FACTS.nearBlocks, FAR = d.far_blocks ?? FACTS.farBlocks;
  let idx = set.length - 1;

  const box = h('div', { class: 'farcv', tabindex: 0, role: 'group', 'aria-label': 'Far view model. Arrow keys orbit, plus and minus zoom.' });
  const dial = h('input', { type: 'range', min: 0, max: set.length - 1, step: 1, value: idx, 'aria-label': 'View distance setting', 'aria-valuetext': '' }) as HTMLInputElement;
  const btns = h('div', { class: 'dialbtns', role: 'radiogroup', 'aria-label': 'View distance' });
  const bb = set.map((s, i) => { const b = h('button', { class: 'chip', type: 'button', role: 'radio', 'aria-checked': String(i === idx), text: s.view_blocks + ' blocks' }); b.addEventListener('click', () => pick(i)); btns.append(b); return b; });
  const ms = h('div', { class: 'big', role: 'status' }), share = h('div', { class: 'big' });
  const msBar = h('i', { style: 'background:var(--amber);width:100%' }), shBar = h('i', { style: 'background:var(--teal);width:100%' });
  stage.append(h('div', { class: 'grid2' }, box,
    h('div', { class: 'dial' },
      h('div', {}, h('div', { class: 'lbl', text: 'distance dial · measured settings only' }), dial, btns),
      h('div', {}, h('div', { class: 'lbl', text: 'frame cost at this setting' }), ms, h('div', { class: 'dialbar' }, msBar)),
      h('div', {}, h('div', { class: 'lbl', text: 'far-view share of the frame' }), share, h('div', { class: 'dialbar' }, shBar)),
      h('ul', { class: 'keyrow' },
        h('li', {}, h('b', { style: 'background:#ffb347' }), `0 to ${NEAR} blocks: rays march real blocks`),
        h('li', {}, h('b', { style: 'background:#62d2c0' }), `${NEAR} to ${FAR}: rays walk a ${FACTS.farGrid}x${FACTS.farGrid} height grid, one cell per ${FACTS.farCellBlocks}x${FACTS.farCellBlocks} blocks (${FACTS.farGridBytes} B)`),
        h('li', {}, h('b', { style: 'background:#15120f' }), 'fog: where rays end'),
        h('li', {}, h('b', { style: 'background:rgba(243,236,223,.35)' }), 'view cone (angle schematic)')),
      h('p', { class: 'hint', text: 'Drag to orbit. Terrain shape is illustrative; the numbers are measured.' }))));

  const R = new T.WebGLRenderer({ antialias: true, powerPreference: 'low-power' });
  R.setPixelRatio(Math.min(2, devicePixelRatio || 1)); box.append(R.domElement);
  const scene = new T.Scene(), BG = new T.Color('#1d1914'); scene.background = BG; 
  const cam = new T.PerspectiveCamera(45, 16 / 9, 1, 600);
  scene.add(new T.AmbientLight('#ffe9c8', 0.9)); const sun = new T.DirectionalLight('#fff1d6', 1.4); sun.position.set(-60, 90, 40); scene.add(sun);
  const hgt = (x: number, z: number) => 2.2 * Math.sin(x * 0.07) + 1.8 * Math.cos(z * 0.09 + 1) + 1.4 * Math.sin((x + z) * 0.04) + 3;
  const box1 = new T.BoxGeometry(1, 1, 1);
  // near: 1-block columns
  const nearPts: [number, number][] = []; for (let x = -NEAR; x < NEAR; x++) for (let z = -NEAR; z < NEAR; z++) if (Math.hypot(x + 0.5, z + 0.5) <= NEAR) nearPts.push([x + 0.5, z + 0.5]);
  const near = new T.InstancedMesh(box1, new T.MeshLambertMaterial({ color: '#ffffff' }), nearPts.length);
  const m4 = new T.Matrix4(), col = new T.Color();
  const baseN: T.Color[] = [], baseF: T.Color[] = [];
  nearPts.forEach(([x, z], i) => { const hh = Math.max(1, Math.round(hgt(x, z))); m4.compose(new T.Vector3(x, hh / 2 - 3, z), new T.Quaternion(), new T.Vector3(0.96, hh, 0.96)); near.setMatrixAt(i, m4); col.set('#ffb347').offsetHSL(0, 0, ((Math.sin(x * 12.9 + z * 78.2) * 43758) % 1) * 0.06 - 0.03 + hh * 0.012); near.setColorAt(i, col); baseN.push(col.clone()); });
  scene.add(near);
  // far: 28x28 coarse cells (784), only outside the near disc
  const G = FACTS.farGrid, CB = FACTS.farCellBlocks, farPts: { x: number; z: number; dist: number }[] = [];
  for (let i = 0; i < G; i++) for (let j = 0; j < G; j++) { const x = (i - G / 2 + 0.5) * CB, z = (j - G / 2 + 0.5) * CB, dist = Math.hypot(x, z); if (dist > NEAR) farPts.push({ x, z, dist }); }
  const far = new T.InstancedMesh(box1, new T.MeshLambertMaterial({ color: '#ffffff' }), farPts.length);
  farPts.forEach((p, i) => { const hh = Math.max(1, hgt(p.x, p.z) + 0.5); m4.compose(new T.Vector3(p.x, hh / 2 - 3, p.z), new T.Quaternion(), new T.Vector3(CB * 0.94, hh, CB * 0.94)); far.setMatrixAt(i, m4); col.set('#62d2c0').offsetHSL(0, -0.1, hh * 0.01 - 0.04); far.setColorAt(i, col); baseF.push(col.clone()); });
  scene.add(far);
  // player + view cone
  const pl = new T.Mesh(new T.ConeGeometry(0.9, 2.6, 8), new T.MeshBasicMaterial({ color: '#f3ecdf' })); pl.position.set(0, 4.5, 0); scene.add(pl);
  const half = Math.PI / 4, sh = new T.Shape(); sh.moveTo(0, 0); sh.absarc(0, 0, FAR, -half, half, false); sh.lineTo(0, 0);
  const cone = new T.Mesh(new T.ShapeGeometry(sh, 32), new T.MeshBasicMaterial({ color: '#f3ecdf', transparent: true, opacity: 0.12, side: T.DoubleSide, fog: false, depthWrite: false }));
  cone.rotation.x = -Math.PI / 2; cone.position.y = 3.2; scene.add(cone); // points along -z... rotated to face +x by default; set below
  const ring = (r: number, c: string) => { const g = new T.RingGeometry(r - 0.25, r + 0.25, 128); const m = new T.Mesh(g, new T.MeshBasicMaterial({ color: c, fog: false })); m.rotation.x = -Math.PI / 2; m.position.y = 3.3; scene.add(m); return m; };
  ring(NEAR, '#ffb347'); const farRing = ring(FAR, '#62d2c0');

  // orbit
  const O = { az: 0.9, el: 0.62, dist: 150 };
  const place = () => { cam.position.set(Math.sin(O.az) * Math.cos(O.el) * O.dist, Math.sin(O.el) * O.dist, Math.cos(O.az) * Math.cos(O.el) * O.dist); cam.lookAt(0, 0, -6); };
  let dirty = true, drag = false, last = [0, 0], idle = 0;
  const resize = () => { const r = box.getBoundingClientRect(); R.setSize(r.width, r.height, false); R.domElement.style.width = '100%'; R.domElement.style.height = '100%'; cam.aspect = r.width / Math.max(1, r.height); cam.updateProjectionMatrix(); dirty = true; };
  new ResizeObserver(resize).observe(box);
  box.addEventListener('pointerdown', (e) => { drag = true; last = [e.clientX, e.clientY]; box.setPointerCapture(e.pointerId); box.style.cursor = 'grabbing'; });
  box.addEventListener('pointermove', (e) => { if (!drag) return; O.az -= (e.clientX - last[0]) * 0.006; O.el = clamp(O.el + (e.clientY - last[1]) * 0.006, 0.12, 1.5); last = [e.clientX, e.clientY]; idle = 0; dirty = true; });
  box.addEventListener('pointerup', () => { drag = false; box.style.cursor = ''; });
  box.addEventListener('keydown', (e) => {
    const k = e.key; let used = true;
    if (k === 'ArrowLeft') O.az += 0.12; else if (k === 'ArrowRight') O.az -= 0.12; else if (k === 'ArrowUp') O.el = clamp(O.el + 0.08, 0.12, 1.5); else if (k === 'ArrowDown') O.el = clamp(O.el - 0.08, 0.12, 1.5);
    else if (k === '+' || k === '=') O.dist = clamp(O.dist - 12, 60, 260); else if (k === '-') O.dist = clamp(O.dist + 12, 60, 260); else used = false;
    if (used) { e.preventDefault(); idle = 0; dirty = true; }
  });
  box.addEventListener('wheel', (e) => { if (!e.ctrlKey && !e.shiftKey) return; e.preventDefault(); O.dist = clamp(O.dist + e.deltaY * 0.1, 60, 260); dirty = true; }, { passive: false });

  const tint = new T.Color();
  function fogTo(vb: number) { // fog by distance from the player: starts at 0.6 of the setting, full at the setting
    const f0 = vb * 0.6, f = (d: number) => clamp((d - f0) / Math.max(1, vb - f0), 0, 1);
    nearPts.forEach(([x, z], i) => { near.setColorAt(i, tint.copy(baseN[i]).lerp(BG, f(Math.hypot(x, z)))); });
    farPts.forEach((p, i) => { far.setColorAt(i, tint.copy(baseF[i]).lerp(BG, f(p.dist))); });
    near.instanceColor!.needsUpdate = true; far.instanceColor!.needsUpdate = true;
  }
  function pick(i: number) {
    idx = clamp(i, 0, set.length - 1); const s = set[idx];
    dial.value = String(idx); dial.setAttribute('aria-valuetext', `${s.view_blocks} blocks`); bb.forEach((b, k) => b.setAttribute('aria-checked', String(k === idx)));
    fogTo(s.view_blocks);
    ms.textContent = fmt(s.frame_ms) + ' ms'; share.textContent = fmt(s.far_share * 100, 0) + '%';
    msBar.style.transform = `scaleX(${clamp(s.frame_ms / FACTS.frameMs, 0, 1)})`; msBar.style.transformOrigin = '0 50%'; msBar.style.width = '100%';
    shBar.style.transform = `scaleX(${clamp(s.far_share, 0, 1)})`; shBar.style.transformOrigin = '0 50%'; shBar.style.width = '100%';
    farRing.visible = true; dirty = true;
  }
  dial.addEventListener('input', () => pick(+dial.value));
  pick(idx); place(); resize();
  const auto = !reduced();
  loop(box, (_t, dt) => {
    idle += dt; if (auto && !drag && idle > 2500) { O.az += dt * 0.00012; dirty = true; }
    if (dirty) { place(); R.render(scene, cam); dirty = false; }
  });
  return true;
}
