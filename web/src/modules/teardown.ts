import { gsap } from 'gsap';
import { SCENES, SCENE_LABEL } from '../config';
import { meta, pix, type Meta, type Pix } from '../lib/data';
import { h, clamp, fmt, fmtI, reduced, whenVisible } from '../lib/dom';
import { PASSES, KIND_NAMES, depthBlocks, gray, rgb, hex, type PassDef } from '../lib/passes';

const VS = `#version 300 es
in vec2 p; out vec2 uv; void main(){ uv=vec2(p.x*.5+.5,.5-p.y*.5); gl_Position=vec4(p,0.,1.); }`;
const FS = `#version 300 es
precision highp float; in vec2 uv; out vec4 o;
uniform sampler2D t; uniform int mode; uniform vec3 tint; uniform float alpha; uniform int ov;
vec3 ramp(float x){ // near: warm white, mid: green, far: deep teal
  vec3 a=vec3(1.,.93,.7), b=vec3(.35,.78,.5), c=vec3(.05,.2,.26);
  return x<.5? mix(a,b,x*2.) : mix(b,c,(x-.5)*2.); }
void main(){
  vec4 s=texture(t,uv); vec3 v=s.rgb*255.; vec3 c=s.rgb; float a=alpha;
  if(mode==1){ float d=(v.r*256.+v.g)/64.; if(v.r*256.+v.g>=65534.) c=vec3(.1,.13,.17); else c=ramp(clamp(sqrt(d/60.),0.,1.)); }
  else if(mode==2){ int k=int(v.r+.5); c = k==0? vec3(.12,.15,.2): k==1? vec3(1.,.7,.28): k==2? vec3(.38,.82,.75): k==3? vec3(1.,.48,.54): vec3(.35,.63,.94); }
  else if(mode==3){ c=tint*s.r; }
  else if(mode==4){ if(v.r>200.){ c=vec3(1.,.35,.29); } else if(v.r<40.){ c=vec3(.93,.9,.8); if(ov==1) a=0.; } else { c=vec3(.2,.18,.16); if(ov==1) a=0.; } }
  else if(mode==5){ if(v.r>128.){ c=tint; } else { c=vec3(.07,.06,.05); if(ov==1) a=0.; } }
  o=vec4(c,a);
}`;

const NAMES = KIND_NAMES;
interface SceneData { meta: Meta; px: Map<string, Pix>; tex: Map<string, WebGLTexture> }

export default async function init(stage: HTMLElement) {
  const avail: { id: string; m: Meta }[] = [];
  for (const id of SCENES) { const m = await meta(id); if (m) avail.push({ id, m }); }
  if (!avail.length) return false;

  const canvas = h('canvas', { 'aria-label': 'Frame teardown viewer', role: 'img' });
  const gl = canvas.getContext('webgl2', { antialias: false, alpha: false });
  if (!gl) { stage.append(h('p', { class: 'msg', text: 'This viewer needs WebGL 2.' })); return true; }
  const prog = gl.createProgram()!;
  for (const [ty, src] of [[gl.VERTEX_SHADER, VS], [gl.FRAGMENT_SHADER, FS]] as const) { const s = gl.createShader(ty)!; gl.shaderSource(s, src); gl.compileShader(s); if (!gl.getShaderParameter(s, gl.COMPILE_STATUS)) throw new Error(gl.getShaderInfoLog(s) ?? 'shader'); gl.attachShader(prog, s); }
  gl.linkProgram(prog); gl.useProgram(prog);
  const vb = gl.createBuffer(); gl.bindBuffer(gl.ARRAY_BUFFER, vb); gl.bufferData(gl.ARRAY_BUFFER, new Float32Array([-1, -1, 1, -1, -1, 1, 1, 1]), gl.STATIC_DRAW);
  const loc = gl.getAttribLocation(prog, 'p'); gl.enableVertexAttribArray(loc); gl.vertexAttribPointer(loc, 2, gl.FLOAT, false, 0, 0);
  const U = (n: string) => gl.getUniformLocation(prog, n);
  const uMode = U('mode'), uTint = U('tint'), uAlpha = U('alpha'), uOv = U('ov');
  gl.enable(gl.SCISSOR_TEST); gl.enable(gl.BLEND); gl.blendFunc(gl.SRC_ALPHA, gl.ONE_MINUS_SRC_ALPHA);

  // ---- state ----
  let cur: SceneData | null = null, curId = avail[0].id;
  const S = { pos: 0, mode: 'wipe' as 'wipe' | 'stack', mix: 0.6, solo: null as string | null, show: new Set<string>(['final']), insp: false, cx: 160, cy: 120, has: false };
  const cache = new Map<string, Promise<SceneData>>();
  const load = (id: string, m: Meta) => {
    let p = cache.get(id);
    if (!p) {
      p = (async () => {
        const px = new Map<string, Pix>(), tex = new Map<string, WebGLTexture>();
        await Promise.all(PASSES.filter((d) => m.passes.includes(d.id)).map(async (d) => { const x = await pix(`${id}/${d.id}.png`); if (x) px.set(d.id, x); }));
        for (const [pid, x] of px) {
          const t = gl.createTexture()!; gl.bindTexture(gl.TEXTURE_2D, t);
          gl.pixelStorei(gl.UNPACK_PREMULTIPLY_ALPHA_WEBGL, false);
          gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, x.w, x.h, 0, gl.RGBA, gl.UNSIGNED_BYTE, new Uint8Array(x.d.buffer, x.d.byteOffset, x.d.byteLength));
          for (const [k, v] of [[gl.TEXTURE_MIN_FILTER, gl.NEAREST], [gl.TEXTURE_MAG_FILTER, gl.NEAREST], [gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE], [gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE]]) gl.texParameteri(gl.TEXTURE_2D, k, v);
          tex.set(pid, t);
        }
        return { meta: m, px, tex };
      })();
      cache.set(id, p);
    }
    return p;
  };
  const defs = (): PassDef[] => (cur ? PASSES.filter((d) => cur!.px.has(d.id)) : []);

  // ---- DOM ----
  const view = h('div', { class: 'tdview', tabindex: 0, role: 'group', 'aria-label': 'Frame viewer. Arrow keys step passes, 1 to 9 solo a pass, I toggles the pixel inspector.' });
  const divEl = h('div', { class: 'div' }), tagA = h('span', { class: 'tag a' }), tagB = h('span', { class: 'tag b' }), cross = h('div', { class: 'cross' });
  cross.hidden = true;
  view.append(canvas, divEl, tagA, tagB, cross);
  const sceneSeg = h('div', { class: 'seg', role: 'radiogroup', 'aria-label': 'Scene' });
  const scBtns = avail.map((a) => { const b = h('button', { type: 'button', role: 'radio', 'aria-checked': String(a.id === curId), text: SCENE_LABEL[a.id] ?? a.id }); b.addEventListener('click', () => void setScene(a.id)); sceneSeg.append(b); return b; });
  const modeSeg = h('div', { class: 'seg', role: 'radiogroup', 'aria-label': 'View mode' });
  const mBtn = (k: 'wipe' | 'stack', t: string) => { const b = h('button', { type: 'button', role: 'radio', 'aria-checked': String(S.mode === k), text: t }); b.addEventListener('click', () => { S.mode = k; sync(); }); modeSeg.append(b); return b; };
  const mWipe = mBtn('wipe', 'Wipe'), mStack = mBtn('stack', 'Stack');
  const slider = h('input', { type: 'range', min: 0, max: 1, step: 0.001, value: 0, 'aria-label': 'Pass scrubber', 'aria-valuetext': '' }) as HTMLInputElement;
  const ticks = h('div', { class: 'ticks' });
  const desc = h('p', { class: 'hint', role: 'status', 'aria-live': 'polite' });
  const metaEl = h('div', { class: 'meta' });
  const list = h('ul', { class: 'stacklist' });
  const mix = h('input', { type: 'range', min: 0.1, max: 1, step: 0.05, value: S.mix, 'aria-label': 'Layer opacity in stack mode' }) as HTMLInputElement;
  const insp = h('div', { class: 'insp' });
  const inspBtn = h('button', { class: 'btn', type: 'button', 'aria-pressed': 'false' }, 'Inspector ', h('span', { class: 'kbd', text: 'I' }));
  stage.append(
    h('div', { class: 'td-top' }, sceneSeg, modeSeg),
    h('div', { class: 'grid2' },
      h('div', {}, view, h('div', { class: 'scrub' }, slider, ticks), desc, metaEl,
        h('p', { class: 'hint' }, h('span', { class: 'kbd', text: '←' }), ' ', h('span', { class: 'kbd', text: '→' }), ' step passes · ', h('span', { class: 'kbd', text: '1-9' }), ' solo · ', h('span', { class: 'kbd', text: 'I' }), ' inspector · drag the picture to wipe · shift+arrows move the inspector'),
        h('p', { class: 'hint', text: 'Good to know: the renderer does not trace all 76,800 pixels. It traces a coarse lattice of rays (160 x 120 positions, 2 x 2 pixels each, corners every 4 rays and split to 2 where a cell needs it) and fills the cells between. The passes hold what the traced rays found, copied to the nearest pixels; the Traced rays pass shows which pixels were really traced.' })),
      h('div', {}, h('div', { class: 'lbl', text: 'layers' }), list, h('div', { style: 'margin-top:10px' }, h('div', { class: 'lbl', text: 'stack opacity' }), mix), h('div', { style: 'margin-top:14px' }, inspBtn), insp)),
  );

  // ---- drawing ----
  let raf = 0;
  const redraw = () => { if (!raf) raf = requestAnimationFrame(() => { raf = 0; render(); }); };
  const pass = (id: string, alpha: number, ov: boolean, x0: number, x1: number) => {
    const tx = cur!.tex.get(id), d = PASSES.find((p) => p.id === id)!; if (!tx) return;
    const W = canvas.width, H = canvas.height;
    gl.scissor(Math.round(x0 * W), 0, Math.max(0, Math.round((x1 - x0) * W)), H);
    gl.bindTexture(gl.TEXTURE_2D, tx); gl.uniform1i(uMode, d.mode); gl.uniform3fv(uTint, d.tint); gl.uniform1f(uAlpha, alpha); gl.uniform1i(uOv, ov ? 1 : 0);
    gl.drawArrays(gl.TRIANGLE_STRIP, 0, 4);
  };
  const visible = (): string[] => {
    const ds = defs().map((d) => d.id);
    if (S.solo) return [S.solo];
    return ds.filter((i) => S.show.has(i));
  };
  function render() {
    if (!cur) return;
    gl!.viewport(0, 0, canvas.width, canvas.height); gl!.scissor(0, 0, canvas.width, canvas.height); gl!.clearColor(0.08, 0.07, 0.06, 1); gl!.clear(gl!.COLOR_BUFFER_BIT);
    const ds = defs();
    if (S.mode === 'wipe') {
      const a = Math.min(ds.length - 1, Math.floor(S.pos + 1e-6)), f = ds.length > 1 ? clamp(S.pos - a, 0, 1) : 0, b = Math.min(ds.length - 1, a + 1);
      pass(ds[a].id, 1, false, 0, 1);
      if (f > 0 && b !== a) pass(ds[b].id, 1, false, 0, f);
      divEl.hidden = f <= 0.001 || f >= 0.999; divEl.style.transform = `translateX(${f * view.clientWidth - 1}px)`;
      tagA.textContent = ds[a].label; tagB.textContent = f > 0.001 ? ds[b].label : ''; tagB.hidden = f <= 0.001; tagA.hidden = f >= 0.999;
    } else {
      divEl.hidden = true; tagB.hidden = true; tagA.hidden = false;
      const v = visible();
      v.forEach((id, i) => pass(id, i === 0 ? 1 : S.mix, i > 0, 0, 1));
      tagA.textContent = S.solo ? `solo: ${PASSES.find((p) => p.id === S.solo)!.label}` : v.map((id) => PASSES.find((p) => p.id === id)!.label).join(' + ') || 'nothing shown';
    }
  }
  const resize = () => { const r = canvas.getBoundingClientRect(), dpr = Math.min(2, devicePixelRatio || 1); canvas.width = Math.max(2, Math.round(r.width * dpr)); canvas.height = Math.max(2, Math.round(r.height * dpr)); redraw(); };
  new ResizeObserver(resize).observe(canvas);

  // ---- UI sync ----
  const rows: { id: string; li: HTMLElement; eye: HTMLButtonElement; solo: HTMLButtonElement }[] = [];
  function buildList() {
    list.replaceChildren(); ticks.replaceChildren(); rows.length = 0;
    defs().forEach((d, i) => {
      const eye = h('button', { class: 'mini', type: 'button', 'aria-pressed': 'false', 'aria-label': `on: show ${d.label} in the stack`, title: 'show in stack', text: 'on' });
      const so = h('button', { class: 'mini', type: 'button', 'aria-pressed': 'false', 'aria-label': `S: solo ${d.label}`, title: 'solo (keys 1-9)', text: 'S' });
      const nm = h('span', { class: 'nm' }, i < 9 ? h('kbd', { text: String(i + 1) }) : null, d.label);
      const go = h('button', { class: 'btn', type: 'button', style: 'all:unset;cursor:pointer', title: d.what }); go.append(nm);
      go.addEventListener('click', () => { S.mode = 'wipe'; S.solo = null; tweenTo(i); });
      eye.addEventListener('click', () => { S.solo = null; S.mode = 'stack'; S.show.has(d.id) ? S.show.delete(d.id) : S.show.add(d.id); sync(); });
      so.addEventListener('click', () => solo(i));
      const li = h('li', {}, go, eye, so); list.append(li); rows.push({ id: d.id, li, eye, solo: so });
      const t = h('button', { type: 'button', text: d.label.split(' ')[0], 'aria-label': `Go to pass ${d.label}` }); t.addEventListener('click', () => { S.mode = 'wipe'; S.solo = null; tweenTo(i); }); ticks.append(t);
    });
    slider.max = String(Math.max(1, defs().length - 1));
  }
  function solo(i: number) {
    const d = defs()[i]; if (!d) return;
    if (S.solo === d.id) { S.solo = null; S.mode = 'wipe'; } else { S.solo = d.id; S.mode = 'stack'; }
    sync();
  }
  function sync() {
    const ds = defs(); if (!ds.length) return;
    const near = Math.round(S.pos);
    slider.value = String(S.pos); slider.disabled = S.mode !== 'wipe';
    slider.setAttribute('aria-valuetext', `${ds[Math.min(ds.length - 1, Math.floor(S.pos))].label}${S.pos % 1 ? ' to ' + ds[Math.min(ds.length - 1, Math.ceil(S.pos))].label : ''}`);
    [mWipe, mStack].forEach((b, k) => b.setAttribute('aria-checked', String((k === 0) === (S.mode === 'wipe'))));
    [...ticks.children].forEach((t, i) => t.toggleAttribute('aria-current', i === near && S.mode === 'wipe'));
    const vis = new Set(visible());
    rows.forEach((r, i) => {
      r.li.dataset.on = String(S.mode === 'wipe' ? i === near : vis.has(r.id)); r.li.classList.toggle('cur', S.mode === 'wipe' && i === near);
      r.eye.setAttribute('aria-pressed', String(S.mode === 'stack' && !S.solo && S.show.has(r.id))); r.solo.setAttribute('aria-pressed', String(S.solo === r.id));
    });
    const d = S.mode === 'wipe' ? ds[near] : S.solo ? ds.find((x) => x.id === S.solo)! : null;
    desc.textContent = d ? `${d.label}: ${d.what}.` : 'Stack: the first shown layer is opaque, the others blend over it.';
    redraw(); readout();
  }
  let tw: gsap.core.Tween | null = null;
  function tweenTo(i: number) {
    const n = defs().length; i = clamp(i, 0, n - 1);
    tw?.kill();
    if (reduced()) { S.pos = i; sync(); return; }
    tw = gsap.to(S, { pos: i, duration: 0.48, ease: 'power3.inOut', onUpdate: sync, onComplete: sync });
  }
  slider.addEventListener('input', () => { tw?.kill(); S.pos = +slider.value; sync(); });
  mix.addEventListener('input', () => { S.mix = +mix.value; redraw(); });

  // wipe drag
  view.addEventListener('pointerdown', (e) => {
    if (S.mode !== 'wipe') { place(e); return; }
    view.setPointerCapture(e.pointerId); tw?.kill();
    const move = (ev: PointerEvent) => { const r = view.getBoundingClientRect(); const f = clamp((ev.clientX - r.left) / r.width, 0, 0.999); S.pos = Math.floor(S.pos + 1e-6) + f; sync(); place(ev); };
    move(e); view.onpointermove = move; view.onpointerup = () => { view.onpointermove = null; };
  });
  view.addEventListener('pointermove', (e) => { if (!view.onpointermove) place(e); });
  view.addEventListener('pointerleave', () => { if (!S.insp) return; });
  function place(e: PointerEvent) {
    const r = view.getBoundingClientRect(); S.cx = clamp(Math.floor(((e.clientX - r.left) / r.width) * 320), 0, 319); S.cy = clamp(Math.floor(((e.clientY - r.top) / r.height) * 240), 0, 239); S.has = true; readout();
  }

  // ---- inspector ----
  function readout() {
    inspBtn.setAttribute('aria-pressed', String(S.insp)); cross.hidden = !(S.insp && S.has);
    if (!S.insp || !cur) { insp.replaceChildren(h('p', { class: 'hint', text: 'Press I (or the button), then hover the picture.' })); return; }
    const i = S.cy * 320 + S.cx, P = cur.px;
    cross.style.left = ((S.cx + 0.5) / 320) * 100 + '%'; cross.style.top = ((S.cy + 0.5) / 240) * 100 + '%';
    const dl = h('dl'); const row = (k: string, v: string, sw?: number[]) => { dl.append(h('dt', { text: k }), h('dd', {}, sw ? h('i', { class: 'sw', style: `background:${hex(sw)}` }) : null, v)); };
    row('pixel', `${S.cx}, ${S.cy}`);
    const f = P.get('final'); if (f) row('final', hex(rgb(f, i)), rgb(f, i));
    const d = P.get('depth'); if (d) { const b = depthBlocks(d, i); row('depth', b === null ? 'sky or fog (no hit)' : `${fmt(b, 2)} blocks`); }
    const k = P.get('kind'); if (k) row('path', NAMES[gray(k, i)] ?? `kind ${gray(k, i)}`);
    const l = P.get('light'); if (l) row('light', `level ${Math.round((gray(l, i) * 32) / 255)} of 32 (${gray(l, i)} / 255)`);
    const s = P.get('shadow'); if (s) { const v = gray(s, i); row('sun shadow', v > 200 ? 'shadowed (keeps 150/256 of its light)' : v < 40 ? 'lit (march found open sky)' : 'no march for this ray'); }
    const t = P.get('tile'); if (t) row('raw tile', hex(rgb(t, i)), rgb(t, i));
    const ry = P.get('rays'); if (ry) row('ray', gray(ry, i) > 128 ? 'traced here' : 'filled from a traced ray nearby');
    const di = P.get('dirty'); if (di) row('redrawn', gray(di, i) > 128 ? 'yes (in a dirty rect)' : 'no');
    insp.replaceChildren(dl);
  }
  inspBtn.addEventListener('click', () => { S.insp = !S.insp; if (!S.has) { S.cx = 160; S.cy = 120; S.has = true; } readout(); });

  // ---- keys: active while the module is on screen and focus is not in a text field ----
  let onScreen = false; whenVisible(stage, (v) => (onScreen = v));
  addEventListener('keydown', (e) => {
    if (!onScreen || e.ctrlKey || e.metaKey || e.altKey) return;
    const t = e.target as HTMLElement; if (t.tagName === 'INPUT' && (t as HTMLInputElement).type !== 'range' || t.tagName === 'SELECT' || t.tagName === 'TEXTAREA') return;
    const n = defs().length; if (!n) return;
    if (e.key === 'i' || e.key === 'I') { inspBtn.click(); e.preventDefault(); return; }
    if (/^[1-9]$/.test(e.key)) { solo(+e.key - 1); e.preventDefault(); return; }
    if (e.shiftKey && e.key.startsWith('Arrow') && S.insp) { S.cx = clamp(S.cx + (e.key === 'ArrowRight' ? 1 : e.key === 'ArrowLeft' ? -1 : 0), 0, 319); S.cy = clamp(S.cy + (e.key === 'ArrowDown' ? 1 : e.key === 'ArrowUp' ? -1 : 0), 0, 239); readout(); e.preventDefault(); return; }
    if ((e.key === 'ArrowRight' || e.key === 'ArrowLeft') && t.tagName !== 'INPUT') {
      S.mode = 'wipe'; S.solo = null; const tgt = tw?.isActive() ? (tw.vars.pos as number) : Math.round(S.pos);
      tweenTo(tgt + (e.key === 'ArrowRight' ? 1 : -1)); e.preventDefault();
    }
  });

  async function setScene(id: string) {
    curId = id; scBtns.forEach((b, i) => b.setAttribute('aria-checked', String(avail[i].id === id)));
    const a = avail.find((x) => x.id === id)!; desc.textContent = 'Loading passes...';
    const sd = await load(id, a.m); if (curId !== id) return;
    const prevId = defs()[Math.round(S.pos)]?.id; cur = sd;
    buildList();
    const keep = defs().findIndex((d) => d.id === prevId); S.pos = keep >= 0 ? keep : 0;
    S.show = new Set([...S.show].filter((x) => sd.px.has(x))); if (S.solo && !sd.px.has(S.solo)) S.solo = null;
    const m = a.m, hr = m.time_of_day.hour, hh = Math.floor(hr), mm = Math.round((hr - hh) * 60);
    const lattice = m.counts.ray_grid[0] * m.counts.ray_grid[1];
    metaEl.replaceChildren(...[['scene', m.scene], ['seed', String(m.seed)], ['hour', `${String(hh).padStart(2, '0')}:${String(mm % 60).padStart(2, '0')}`], ['rays traced', `${fmtI(m.counts.rays)} of ${fmtI(lattice)}`], ['march steps', fmtI(m.counts.steps)], ['far-view rays', fmtI(m.counts.far_rays)], ['sun marches', fmtI(m.counts.shadow_marches)]].map(([k, v]) => h('span', {}, k + ' ', h('b', { text: v }))));
    sync();
  }
  await setScene(curId);
  resize();
  return true;
}
