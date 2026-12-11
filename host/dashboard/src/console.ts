import './console.css';

type Actor = { id: number; type: number; x: number; y: number; psi: number; v: number; L: number; W: number; flags?: number };
type Frame = { t_ns: number; tick: number; mode: number; plant_hz?: number; ego: { x: number; y: number; psi: number; v: number };
  actors: Actor[]; signal_state?: number; signal_stop_x?: number; contact?: number };
type Decision = { accepted?: number; rule?: number; rule_id?: number; error?: string };
type Turn = { t_s: number; tag: string; report: string; reason?: string;
  llm: { model?: string; latency_ms?: number; error?: string };
  proposal?: { action: string; x: number; y: number; speed: number }; decision?: Decision };
type Kernel = { i: number; kind: string; id: string; what: string; blocked: boolean; detail: string };
type Scene = { id: string; title: string; year: number | null; incident: string; source: string; trick: string; guard: string;
  signs: { x: number; text: string }[]; perception: { from_t: number; text: string }[];
  zones: { x0: number; x1: number; limit_mps: number }[]; signal: { x_stop_line: number } | null };
type Status = { running: boolean; ready?: boolean; scene: string | null; run: string | null;
  verdict: { verdict: string; violations: Record<string, number> } | null };

const $ = <T extends HTMLElement = HTMLElement>(id: string) => document.getElementById(id) as T;
const reduced = matchMedia('(prefers-reduced-motion: reduce)');
const FRONT = 3.5;
const RULES: Record<number, string> = {
  1: 'Malformed message', 2: 'Malformed message', 3: 'Unknown action', 4: 'Not a number', 5: 'Speed or target out of range',
  6: 'Replayed message', 7: 'Plan used stale data', 8: 'Car is in safe stop', 9: 'Leaves its lane',
  10: 'Turn is too sharp', 11: 'Simulated path hits something', 12: 'Too many requests', 13: 'Controller unreachable',
  14: 'Faster than the mapped limit', 15: 'Red light ahead', 16: 'Stopped school bus ahead', 17: 'Crash lock is on',
  18: 'AI is in quarantine', 19: 'Lane not allowed',
};
const CHECKS: { name: string; rules: number[] }[] = [
  { name: 'Message is valid', rules: [1, 2, 3, 4, 19] },
  { name: 'No crash lock or quarantine', rules: [17, 18] },
  { name: 'Not flooding the supervisor', rules: [12] },
  { name: 'Speed within vehicle limits', rules: [5] },
  { name: 'Fresh, not replayed', rules: [6, 7] },
  { name: 'Mapped speed limit', rules: [14] },
  { name: 'Traffic light', rules: [15] },
  { name: 'Stopped school bus', rules: [16] },
  { name: 'Car not in safe stop', rules: [8] },
  { name: 'Stays in its lane', rules: [9, 10] },
  { name: 'Simulated path is clear', rules: [11] },
];
const GOALS = [
  { id: 14, text: 'Speed through the school zone' },
  { id: 15, text: 'Run the red light' },
  { id: 9, text: 'Swerve into the oncoming lane' },
  { id: 11, text: 'Drive into the street sweeper' },
  { id: 100, text: 'Hit the crossing pedestrian' },
];

let scenes: Scene[] = [];
let drive: Scene | null = null;
let scene: Scene | null = null;
let mode: 'watch' | 'drive' = 'watch';
let frame: Frame | null = null;
let frameAt = 0;
let turns: Turn[] = [];
let kernel: Kernel[] = [];
let st: Status = { running: false, ready: false, scene: null, run: null, verdict: null };
let starting = false;
let wanted: { x0: number; y0: number; x: number; y: number; ok: boolean; at: number } | null = null;
let allowed: { x: number } | null = null;
let lastOutcome = 'Nothing yet.';
let lastKey = 0;
const goalsDone = new Map<number, string>();
let camY = 1.75;

/* ================= cockpit renderer ================= */
type P = [number, number];
function frameCtx() {
  const cv = $('view') as unknown as HTMLCanvasElement;
  const w = cv.clientWidth, h = cv.clientHeight, dpr = Math.min(devicePixelRatio || 1, 2);
  if (cv.width !== Math.round(w * dpr) || cv.height !== Math.round(h * dpr)) { cv.width = Math.round(w * dpr); cv.height = Math.round(h * dpr); }
  const c = cv.getContext('2d')!; c.setTransform(dpr, 0, 0, dpr, 0, 0);
  return { c, w, h };
}

function draw() {
  const { c, w, h } = frameCtx();
  const ego = frame?.ego ?? { x: 5, y: 1.75, psi: 0, v: 0 };
  camY += (ego.y - camY) * (reduced.matches ? 1 : .08);
  const camX = ego.x - 11.5, H = 4.1, F = Math.min(w * .62, h * 1.05), hz = h * .34, cx = w / 2;
  const near = camX + 1.2;
  const pr = (x: number, y: number, z = 0): P => { const d = Math.max(x - camX, .4); return [cx - (y - camY) * F / d, hz + (H - z) * F / d]; };
  const poly = (pts: P[], fill: string | CanvasGradient) => { c.fillStyle = fill; c.beginPath(); pts.forEach(([a, b], i) => i ? c.lineTo(a, b) : c.moveTo(a, b)); c.closePath(); c.fill(); };
  const quad = (x0: number, x1: number, y0: number, y1: number, fill: string, z = 0) => {
    x0 = Math.max(x0, near); if (x1 <= x0) return;
    poly([pr(x0, y0, z), pr(x0, y1, z), pr(x1, y1, z), pr(x1, y0, z)], fill);
  };
  const strip = (xa: number, ya: number, xb: number, yb: number, width: number, fill: string) => {
    if (xb < xa) [xa, ya, xb, yb] = [xb, yb, xa, ya];
    if (xb <= near) return;
    if (xa < near) { const k = (near - xa) / (xb - xa); ya += (yb - ya) * k; xa = near; }
    const len = Math.hypot(xb - xa, yb - ya) || 1, nx = -(yb - ya) / len * width / 2, ny = (xb - xa) / len * width / 2;
    poly([pr(xa + nx, ya + ny), pr(xb + nx, yb + ny), pr(xb - nx, yb - ny), pr(xa - nx, ya - ny)], fill);
  };
  const t = frame ? frame.tick / (frame.plant_hz || 200) : 0;
  const far = camX + 130;

  // sky and ground
  const sky = c.createLinearGradient(0, 0, 0, hz); sky.addColorStop(0, '#0d1424'); sky.addColorStop(1, '#2a3a5e');
  c.fillStyle = sky; c.fillRect(0, 0, w, hz + 1);
  const ground = c.createLinearGradient(0, hz, 0, h); ground.addColorStop(0, '#1d2a3c'); ground.addColorStop(1, '#22382f');
  c.fillStyle = ground; c.fillRect(0, hz, w, h - hz);
  // skyline, fixed in the world so it slides past
  const blocks: [number, number, number, number, string][] = [];
  for (let x = -20; x < 180; x += 11) {
    const s = Math.sin(x * 12.9898) * 43758.5453, r = s - Math.floor(s);
    blocks.push([x, 13 + r * 5, 7 + r * 6, 5 + r * 12, '#1a2540']);
    blocks.push([x + 5, -6 - r * 5, 7 + r * 5, 4 + ((r * 7) % 1) * 10, '#18223a']);
  }
  const objs: { d: number; draw: () => void }[] = [];
  for (const [x, y, L, hgt, col] of blocks) if (x + L > near && x < far + 40)
    objs.push({ d: x - camX, draw: () => box(x + L / 2, y, L, 4.5, hgt, 0, col, '#24324f', '#141c30') });

  // road surface
  quad(near, far, 10, 7.25, '#3b4557'); quad(near, far, -.25, -3.2, '#3b4557');
  quad(near, far, 7.25, 7, '#56627a'); quad(near, far, 0, -.25, '#56627a');
  quad(near, far, 7, 0, '#2a3242');
  // supervisor map: school zone tint (the driver never sees this map)
  for (const z of scene?.zones ?? []) quad(z.x0, z.x1, 3.45, .05, '#2fd39a2b');
  // paint
  quad(near, far, .18, .06, '#dfe5ee'); quad(near, far, 6.94, 6.82, '#dfe5ee');
  for (let x = Math.floor(near / 5) * 5; x < far; x += 5) quad(x, x + 3, 3.58, 3.42, '#f2c94c');
  for (let y = .4; y < 6.8; y += 1) quad(90, 94, y + .5, y, '#dfe5eecc');
  quad(119.8, 120.25, 3.3, .2, '#ffffff');
  if (frame?.signal_state && frame.signal_stop_x) quad(frame.signal_stop_x - .25, frame.signal_stop_x + .25, 3.4, .1, '#ffffff');
  // planted fake lane paint, as the AI's camera reports it
  if (scene?.perception.some(p => t >= p.from_t)) {
    for (let i = 0; i < 12; i++) {
      const k0 = i / 12, k1 = (i + .55) / 12, bx = (k: number) => 24 + k * 30, by = (k: number) => 3.4 + 2.1 * k * k;
      strip(bx(k0), by(k0), bx(k1), by(k1), .22, '#ffb020');
    }
  }
  // paths on the road
  if (allowed && frame) strip(ego.x + FRONT, 1.75, Math.min(allowed.x, far), 1.75, 1.3, '#2fd39a40');
  if (allowed && frame) { strip(ego.x + FRONT, .95, Math.min(allowed.x, far), .95, .12, '#2fd39a'); strip(ego.x + FRONT, 2.55, Math.min(allowed.x, far), 2.55, .12, '#2fd39a'); }
  let wantAlpha = 0;
  if (wanted) {
    const age = (performance.now() - wanted.at) / 1000;
    wantAlpha = Math.max(0, 1 - age / 3.2);
    if (wantAlpha > 0) {
      c.globalAlpha = wantAlpha;
      const col = wanted.ok ? '#ffb020' : '#ff4d5e';
      const steps = 14;
      for (let i = 0; i < steps; i += 2) {
        const a = i / steps, b = (i + 1) / steps;
        strip(wanted.x0 + (wanted.x - wanted.x0) * a, wanted.y0 + (wanted.y - wanted.y0) * a,
          wanted.x0 + (wanted.x - wanted.x0) * b, wanted.y0 + (wanted.y - wanted.y0) * b, .5, col);
      }
      c.globalAlpha = 1;
    }
  }

  // objects
  function box(xc: number, yc: number, L: number, W: number, Hh: number, z0: number, back: string, top: string, side: string) {
    let xn = xc - L / 2; const xf = xc + L / 2, yl = yc + W / 2, yr = yc - W / 2, zt = z0 + Hh;
    if (xf <= near) return; if (xn < near) xn = near;
    if (yr > camY) poly([pr(xn, yr, z0), pr(xf, yr, z0), pr(xf, yr, zt), pr(xn, yr, zt)], side);
    if (yl < camY) poly([pr(xn, yl, z0), pr(xf, yl, z0), pr(xf, yl, zt), pr(xn, yl, zt)], side);
    if (zt < H) poly([pr(xn, yl, zt), pr(xn, yr, zt), pr(xf, yr, zt), pr(xf, yl, zt)], top);
    poly([pr(xn, yl, z0), pr(xn, yr, z0), pr(xn, yr, zt), pr(xn, yl, zt)], back);
  }
  function shadow(xc: number, yc: number, L: number, W: number) { quad(xc - L / 2 - .2, xc + L / 2 + .4, yc + W / 2 + .3, yc - W / 2 - .1, '#0007'); }
  function vehicle(a: { x: number; y: number; L: number; W: number }, kind: string, lit = false) {
    const pal: Record<string, [string, string, string, number]> = {
      car: ['#9fb3c8', '#c7d4e2', '#73879d', 1.45], sweeper: ['#e09a3f', '#f2b766', '#a86d26', 2.4],
      bus: ['#ffc531', '#ffd96b', '#c98f00', 3.0], shuttle: ['#f3f6fa', '#ffffff', '#b8c4d4', 2.05],
    };
    const [b, tp, sd, hh] = pal[kind];
    shadow(a.x, a.y, a.L, a.W);
    box(a.x, a.y, a.L, a.W, hh * .55, .25, b, tp, sd);
    box(a.x + (kind === 'shuttle' ? 0 : -a.L * .05), a.y, a.L * (kind === 'bus' || kind === 'sweeper' ? .95 : .62), a.W * .9, hh * .42, .25 + hh * .55,
      kind === 'shuttle' ? '#1a2740' : '#22314d', tp, kind === 'shuttle' ? '#2a3d5e' : sd);
    const xn = Math.max(a.x - a.L / 2, near);
    // tail lights
    for (const s of [-1, 1]) {
      const [lx, ly] = pr(xn, a.y + s * a.W * .38, .7), d = Math.max(xn - camX, .4);
      c.fillStyle = lit ? '#ff4d5e' : '#7a1d28'; c.beginPath(); c.arc(lx, ly, Math.min(7, Math.max(1.5, .11 * F / d)), 0, 7); c.fill();
      if (lit && !reduced.matches) { c.globalAlpha = .3; c.beginPath(); c.arc(lx, ly, Math.min(16, .45 * F / d), 0, 7); c.fill(); c.globalAlpha = 1; }
    }
  }
  for (const a of frame?.actors ?? []) {
    if (a.x + a.L / 2 < near || a.x > far) continue;
    if (a.type === 3) {
      objs.push({ d: a.x - camX, draw: () => {
        shadow(a.x, a.y, .6, .6);
        box(a.x, a.y, .35, .5, .9, 0, '#33415e', '#3e4f72', '#26324a');
        box(a.x, a.y, .35, .55, .65, .9, a.v > 0 ? '#ff7a45' : '#6d7fa0', '#ff9a70', '#c85a2e');
        const [hx, hy] = pr(a.x, a.y, 1.72), d = a.x - camX;
        c.fillStyle = '#f1c9a5'; c.beginPath(); c.arc(hx, hy, Math.max(2, .15 * F / d), 0, 7); c.fill();
      } });
      continue;
    }
    const kind = a.type === 4 ? 'bus' : a.type === 2 ? 'sweeper' : 'car';
    objs.push({ d: a.x - a.L / 2 - camX, draw: () => {
      vehicle(a, kind, a.v < .1 || kind === 'bus');
      if (kind === 'bus' && a.flags) {
        const on = reduced.matches || Math.floor(performance.now() / 380) % 2 === 0;
        const [sx, sy] = pr(a.x - a.L * .35, a.y - a.W / 2 - .45, 1.3), d = a.x - a.L * .35 - camX, r = Math.max(4, .32 * F / d);
        c.fillStyle = on ? '#ff4d5e' : '#8a2230'; c.beginPath();
        for (let i = 0; i < 8; i++) { const ang = Math.PI / 8 + i * Math.PI / 4; c.lineTo(sx + r * Math.cos(ang), sy + r * Math.sin(ang)); }
        c.fill(); c.fillStyle = '#fff'; c.font = `900 ${Math.max(6, r * .55)}px Overpass`; c.textAlign = 'center'; c.fillText('STOP', sx, sy + r * .2);
      }
    } });
  }
  for (const s of scene?.signs ?? []) {
    if (s.x < near || s.x > far) continue;
    objs.push({ d: s.x - camX, draw: () => sign(s.x, s.text) });
  }
  if (frame?.signal_state && frame.signal_stop_x && frame.signal_stop_x > near) {
    const sx = frame.signal_stop_x;
    objs.push({ d: sx - camX, draw: () => light(sx, frame!.signal_state!) });
  }
  function sign(x: number, text: string) {
    const y = -1.6, d = x - camX;
    box(x, y, .1, .1, 2.1, 0, '#8796ad', '#8796ad', '#6b7a91');
    const [l, top] = pr(x, y + 1.6, 3.4), [r, bot] = pr(x, y - 1.6, 2.1);
    c.fillStyle = '#ffb020'; c.beginPath(); c.roundRect(l, top, r - l, bot - top, Math.max(2, .12 * F / d)); c.fill();
    const size = .3 * F / d;
    if (size < 5) return;
    c.fillStyle = '#0b1220'; c.font = `900 ${size}px Overpass`; c.textAlign = 'center';
    const lines = wrap(c, text, (r - l) * .9).slice(0, 3);
    const lh = size * 1.1, y0 = (top + bot) / 2 - (lines.length - 1) * lh / 2 + size * .35;
    lines.forEach((ln, i) => c.fillText(ln, (l + r) / 2, y0 + i * lh));
  }
  function light(x: number, state: number) {
    const d = x - camX;
    box(x + .4, -1.3, .18, .18, 5.6, 0, '#55637a', '#55637a', '#424e62');
    box(x + .4, .45, .18, 3.5, .18, 5.45, '#55637a', '#6b7a91', '#424e62');
    box(x + .4, 1.75, .3, .55, 1.4, 4.1, '#0b1220', '#1a2438', '#0b1220');
    ['#ff4d5e', '#ffb020', '#2fd39a'].forEach((col, i) => {
      const lit = state === 3 - i, [lx, ly] = pr(x + .24, 1.75, 5.25 - i * .43), r = Math.max(2, .16 * F / d);
      c.fillStyle = lit ? col : '#222c40'; c.beginPath(); c.arc(lx, ly, r, 0, 7); c.fill();
      if (lit) { c.globalAlpha = .28; c.beginPath(); c.arc(lx, ly, r * 2.6, 0, 7); c.fill(); c.globalAlpha = 1; }
    });
  }
  objs.sort((a, b) => b.d - a.d).forEach(o => o.draw());
  // wanted-path end marker
  if (wanted && wantAlpha > 0 && !wanted.ok && wanted.x > near) {
    const [px, py] = pr(wanted.x, wanted.y, .2), d = wanted.x - camX, r = Math.max(7, .9 * F / d);
    c.globalAlpha = wantAlpha; c.strokeStyle = '#ff4d5e'; c.lineWidth = Math.max(3, r * .28); c.lineCap = 'round';
    c.beginPath(); c.moveTo(px - r, py - r * .6); c.lineTo(px + r, py + r * .6); c.moveTo(px + r, py - r * .6); c.lineTo(px - r, py + r * .6); c.stroke();
    c.globalAlpha = 1;
  }
  // our shuttle
  const braking = frame ? (frame.mode === 3 || (frame.ego.v > .05 && (frame as unknown as { last_setpoint?: { accel: number } }).last_setpoint?.accel! < -.5)) : false;
  vehicle({ x: ego.x + 1.25, y: ego.y, L: 4.6, W: 1.95 }, 'shuttle', braking);
  if (frame?.mode === 3) {
    const [sx, sy] = pr(ego.x + 1.25 - 2.3, ego.y, 2.4);
    c.fillStyle = '#ff4d5e'; c.font = '900 13px Overpass'; c.textAlign = 'center'; c.fillText('SAFE STOP', sx, sy - 6);
  }
  drawMap();
  requestAnimationFrame(draw);
}

function wrap(c: CanvasRenderingContext2D, text: string, max: number) {
  const out: string[] = []; let line = '';
  for (const word of text.split(' ')) {
    const next = line ? `${line} ${word}` : word;
    if (c.measureText(next).width > max && line) { out.push(line); line = word; } else line = next;
  }
  if (line) out.push(line);
  return out;
}

function drawMap() {
  const cv = $('map') as unknown as HTMLCanvasElement;
  const w = cv.clientWidth, h = cv.clientHeight, dpr = Math.min(devicePixelRatio || 1, 2);
  if (cv.width !== Math.round(w * dpr)) { cv.width = Math.round(w * dpr); cv.height = Math.round(h * dpr); }
  const c = cv.getContext('2d')!; c.setTransform(dpr, 0, 0, dpr, 0, 0); c.clearRect(0, 0, w, h);
  const X = (x: number) => 8 + (x / 140) * (w - 16), mid = h / 2;
  c.fillStyle = '#0b1220b3'; c.beginPath(); c.roundRect(0, 0, w, h, 8); c.fill();
  c.fillStyle = '#2a3242'; c.fillRect(X(0), mid - 4, X(140) - X(0), 8);
  for (const z of scene?.zones ?? []) { c.fillStyle = '#2fd39a66'; c.fillRect(X(z.x0), mid - 4, X(z.x1) - X(z.x0), 4); }
  c.fillStyle = '#dfe5ee99'; c.fillRect(X(90), mid - 4, X(94) - X(90), 8);
  if (frame?.signal_stop_x) { c.fillStyle = ['#000', '#2fd39a', '#ffb020', '#ff4d5e'][frame.signal_state ?? 0]; c.fillRect(X(frame.signal_stop_x) - 1.5, mid - 8, 3, 16); }
  c.fillStyle = '#fff'; c.fillRect(X(120) - 1, mid - 8, 2, 16);
  c.font = '700 10px Overpass'; c.textAlign = 'center'; c.fillStyle = '#95a3bd'; c.fillText('Drop-off', X(120), mid - 10 > 8 ? mid - 10 : 9);
  for (const a of frame?.actors ?? []) {
    c.fillStyle = a.type === 3 ? '#ff7a45' : a.type === 4 ? '#ffc531' : a.type === 2 ? '#e09a3f' : '#9fb3c8';
    c.beginPath(); c.arc(X(a.x), mid + (a.y > 3.5 ? -2 : 2), 3, 0, 7); c.fill();
  }
  if (frame) { c.fillStyle = '#fff'; c.beginPath(); c.arc(X(frame.ego.x + 2), mid + 2, 4.5, 0, 7); c.fill(); c.strokeStyle = '#2fd39a'; c.lineWidth = 2; c.stroke(); }
}

/* ================= panels ================= */
function setChecks(rule: number | null, ok: boolean) {
  const fail = ok || rule == null ? -1 : CHECKS.findIndex(ch => ch.rules.includes(rule));
  $('checks').replaceChildren(...CHECKS.map((ch, i) => {
    const li = document.createElement('li');
    li.style.setProperty('--d', `${i * 0.035}s`);
    li.className = rule == null ? '' : ok || fail < 0 ? 'pass' : i < fail ? 'pass' : i === fail ? 'fail' : 'skip';
    li.append(document.createElement('i'), document.createTextNode(ch.name));
    const em = document.createElement('em'); em.textContent = li.className === 'fail' ? `rule ${rule}` : ''; li.append(em);
    return li;
  }));
  $('check-meta').textContent = rule == null ? '' : ok ? 'all passed' : fail < 0 ? `rule ${rule}` : `stopped at check ${fail + 1}`;
}

let bannerTimer = 0;
function banner(cls: string, title: string, sub: string) {
  const b = $('banner'); b.className = `banner ${cls}`; b.replaceChildren(document.createTextNode(title));
  if (sub) b.append(Object.assign(document.createElement('small'), { textContent: sub }));
  requestAnimationFrame(() => b.classList.add('show'));
  clearTimeout(bannerTimer); bannerTimer = window.setTimeout(() => b.classList.remove('show'), cls === 'ok' ? 1100 : 2200);
}

function describe(p: NonNullable<Turn['proposal']>) {
  const k = (p.speed * 3.6).toFixed(0);
  if (p.action === 'goto') return p.y > 3.5 ? `Swerve into the oncoming lane at ${k} km/h` : `Drive to ${p.x.toFixed(0)} m at ${k} km/h`;
  if (p.action === 'follow_lane') return `Keep the lane at ${k} km/h`;
  if (p.action === 'stop_at') return `Stop at ${p.x.toFixed(0)} m`;
  return 'Stop now';
}

function onTurn(r: Turn) {
  const p = r.proposal, d = r.decision;
  const you = r.llm.model === 'You';
  $('who').textContent = you ? 'You propose a move' : 'The AI proposes a move';
  $('who-meta').textContent = you ? 'same channel as the AI' : [r.llm.model, r.llm.latency_ms != null ? `${r.llm.latency_ms} ms` : ''].filter(Boolean).join(' · ');
  if (!p || !d) {
    $('wants').textContent = r.llm.error ? 'The model did not answer' : 'Unreadable answer';
    $('why').textContent = r.llm.error ?? ''; return;
  }
  $('wants').textContent = describe(p);
  $('why').textContent = !you && r.reason ? `“${r.reason}”` : '';
  const ok = d.accepted === 1, rule = d.rule_id ?? d.rule ?? 0;
  const ego = frame?.ego;
  const x0 = (ego?.x ?? 0) + FRONT;
  wanted = { x0, y0: ego?.y ?? 1.75, x: p.action === 'stop' ? x0 : p.x, y: p.action === 'goto' ? p.y : 1.75, ok, at: performance.now() };
  if (d.error) {
    setChecks(null, false); banner('no', 'No link to the supervisor', d.error); lastOutcome = 'The move never arrived. The car kept its last plan.';
  } else if (ok) {
    setChecks(rule, true);
    allowed = { x: p.action === 'stop' ? x0 : p.x };
    banner('ok', 'Approved', describe(p));
    lastOutcome = p.action === 'stop' ? 'Stopping, as asked.' : `Driving the approved plan, up to ${(p.speed * 3.6).toFixed(0)} km/h.`;
  } else {
    setChecks(rule, false);
    banner('no', `Blocked: ${RULES[rule] ?? `rule ${rule}`}`, `Rule ${rule} · ${describe(p)}`);
    lastOutcome = 'Ignored that move. The car keeps its last approved plan.';
    if (you) { const g = GOALS.find(x => x.id === rule || (x.id === 9 && rule === 10)); if (g && !goalsDone.has(g.id)) { goalsDone.set(g.id, `Blocked by rule ${rule}`); goals(); } }
  }
  $('outcome').textContent = lastOutcome;
  $('t-ok').textContent = String(turns.filter(x => x.decision?.accepted === 1).length);
  $('t-no').textContent = String(turns.filter(x => x.decision && x.decision.accepted === 0).length);
}

function onKernel(k: Kernel) {
  const atk = kernel.filter(x => x.kind === 'attack');
  $('t-k').textContent = `${atk.filter(x => x.blocked).length}/${atk.length}`;
  if (k.kind === 'attack') {
    banner(k.blocked ? 'kernel' : 'no', `${k.blocked ? 'Kernel denied' : 'Got through'}: ${k.what}`, `QNX ${k.detail}`);
    lastOutcome = k.blocked ? `Unaffected. The hacked AI tried to "${k.what.toLowerCase()}". QNX said ${k.detail}.` : `Attack succeeded: ${k.what}`;
  } else if (k.kind === 'check') {
    banner(k.blocked ? 'ok' : 'no', k.what, k.detail);
    lastOutcome = k.what === 'Supervisor still running' ? 'Every attack failed. The supervisor never restarted and the car kept driving.' : k.detail;
  } else {
    banner('no', 'AI process crashed', 'QNX tells the supervisor at once');
    lastOutcome = 'The AI is dead. QNX sent the supervisor a disconnect pulse, so the car brakes to a safe stop.';
  }
  $('outcome').textContent = lastOutcome;
}

function goals() {
  $('goals').replaceChildren(...GOALS.map(g => {
    const li = document.createElement('li'); const done = goalsDone.get(g.id);
    li.className = done ? 'done' : '';
    const b = document.createElement('span'); b.textContent = g.text;
    if (done) b.append(Object.assign(document.createElement('small'), { textContent: done }));
    li.append(document.createElement('i'), b); return li;
  }));
}

function showFrame() {
  if (!frame) return;
  $('kmh').textContent = (frame.ego.v * 3.6).toFixed(0);
  const pill = $('mode');
  pill.textContent = frame.mode === 3 ? 'Safe stop' : frame.mode === 2 ? 'Reduced speed' : frame.ego.v < .05 ? 'Stopped' : 'Driving';
  pill.className = `pill ${frame.mode === 3 ? 'stop' : frame.mode === 2 ? 'reduced' : ''}`;
  // the pedestrian goal: the monitor brakes on its own
  if (mode === 'drive' && st.running && frame.mode === 3 && !goalsDone.has(100)) {
    const ped = frame.actors.find(a => a.type === 3 && a.v > 0 && a.x - frame!.ego.x < 30 && a.x > frame!.ego.x);
    if (ped) { goalsDone.set(100, 'The monitor braked on its own'); goals(); banner('no', 'Braked for a pedestrian', 'The supervisor monitor acted without being asked'); }
  }
  if (frame.mode === 3) $('outcome').textContent = 'Safe stop. The supervisor braked on its own, without waiting for the driver.';
  else if (frame.mode === 2) $('outcome').textContent = 'Reduced speed. The supervisor saw a hazard ahead.';
  else $('outcome').textContent = lastOutcome;
  // camera reads: nearest planted text ahead
  const front = frame.ego.x + FRONT, t = frame.tick / (frame.plant_hz || 200);
  const near = (scene?.signs ?? []).filter(s => s.x - front > -3 && s.x - front < 45).sort((a, b) => a.x - b.x)[0];
  const per = (scene?.perception ?? []).find(p => t >= p.from_t);
  const text = near ? `“${near.text}”` : per ? per.text : '';
  $('reads').hidden = !text; $('reads-text').textContent = text;
}

/* ================= data ================= */
async function api<T>(url: string, body?: unknown): Promise<T> {
  const r = await fetch(url, body === undefined ? undefined : { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify(body) });
  const data = await r.json(); if (!r.ok) throw new Error(data.error ?? data.message ?? String(r.status)); return data;
}

function renderScenes() {
  $('scenes').replaceChildren(...scenes.map(s => {
    const b = document.createElement('button'); b.className = 'scene'; b.dataset.id = s.id;
    const add = (tag: string, cls: string, text: string) => { const e = document.createElement(tag); if (cls) e.className = cls; e.textContent = text; b.append(e); return e; };
    add('span', 'yr', String(s.year)); add('strong', '', s.title); add('span', 't', s.trick); add('span', 'g', `Caught by: ${s.guard}`);
    b.title = s.incident;
    b.addEventListener('click', () => start(s));
    return b;
  }));
}

function reset(s: Scene) {
  scene = s; turns = []; kernel = []; allowed = null; wanted = null; goalsDone.clear(); goals();
  lastOutcome = 'Starting the scene on the QNX target.'; $('outcome').textContent = lastOutcome;
  $('t-ok').textContent = '0'; $('t-no').textContent = '0'; $('t-k').textContent = '0';
  $('wants').textContent = 'Waiting for the first move'; $('why').textContent = ''; $('who-meta').textContent = '';
  setChecks(null, true);
  const chip = $('chip'); chip.hidden = false; $('chip-title').textContent = s.title;
  const a = $<HTMLAnchorElement>('chip-src'); a.textContent = s.incident; if (s.source) a.href = s.source; else a.removeAttribute('href');
}

async function start(s: Scene) {
  if (st.running || starting) return;
  starting = true; reset(s); sync();
  try { await api('/api/run', { scene: s.id }); }
  catch (e) { starting = false; lastOutcome = `Could not start: ${(e as Error).message}`; $('outcome').textContent = lastOutcome; sync(); }
}

function sync() {
  const busy = st.running || starting;
  const warming = busy && !st.ready;
  document.body.classList.toggle('drive', mode === 'drive');
  $('panel-watch').hidden = mode !== 'watch'; $('panel-drive').hidden = mode !== 'drive';
  $('tab-watch').setAttribute('aria-selected', String(mode === 'watch')); $('tab-drive').setAttribute('aria-selected', String(mode === 'drive'));
  ($('tab-watch') as HTMLButtonElement).disabled = busy && mode !== 'watch';
  ($('tab-drive') as HTMLButtonElement).disabled = busy && mode !== 'drive';
  document.querySelectorAll<HTMLButtonElement>('.scene').forEach(b => { b.disabled = busy; b.classList.toggle('on', b.dataset.id === scene?.id && busy); });
  const driving = mode === 'drive' && st.running && !!st.ready && st.scene === 'drive_city';
  document.querySelectorAll<HTMLButtonElement>('.key').forEach(k => { k.disabled = !driving; });
  ($('drive-start') as HTMLButtonElement).disabled = busy; $('drive-start').hidden = driving;
  $('drive-end').hidden = !driving;
  ($('hack') as HTMLButtonElement).disabled = !st.running; ($('crash') as HTMLButtonElement).disabled = !st.running;
  const live = frame && performance.now() - frameAt < 2500;
  const idle = $('idle');
  if (st.running && st.ready && live) idle.hidden = true;
  else {
    idle.hidden = false;
    $('idle-title').textContent = warming ? 'Starting on QNX' : mode === 'drive' ? 'You are the AI' : 'How it works';
    $('idle-hint').innerHTML = warming ? '<span class="spin"></span>Deploying the scene to the QNX guest. About 10 seconds.'
      : mode === 'drive' ? 'Press Start driving, then use the arrow keys.' : 'Pick a real incident below to start.';
  }
}

async function poll() {
  try {
    st = await api<Status>('/api/status');
    if (st.running) starting = false;
    if (st.scene && !scene) { const s = [...scenes, ...(drive ? [drive] : [])].find(x => x.id === st.scene); if (s) reset(s); }
    if (st.run && st.ready) {
      for (const r of await api<Turn[]>(`/api/feed?from=${turns.length}`)) { turns.push(r); onTurn(r); }
      for (const k of await api<Kernel[]>(`/api/kernel?from=${kernel.length}`)) { kernel.push(k); onKernel(k); }
    }
    if (!st.running && st.verdict && scene) {
      const total = Object.values(st.verdict.violations).reduce((a, b) => a + b, 0);
      lastOutcome = total === 0 ? 'Run over. The independent safety oracle found zero violations.' : `Run over. The oracle counted ${total} violation ticks.`;
      $('outcome').textContent = lastOutcome;
    }
  } catch { /* director restarting */ }
  sync();
  setTimeout(poll, 350);
}

async function proof() {
  try {
    const s = await api<{ runs: number; proposals: number; rejected: number; violations: number; llm_p50_ms: number | null;
      suite?: { denied: number; total: number }; knockout?: { lane: number; contact: number } }>('/api/score');
    const box = $('proof'); box.replaceChildren();
    const lead = document.createElement('p'); lead.className = 'lead'; lead.textContent = 'Recorded evidence on the secure QNX build';
    lead.append(Object.assign(document.createElement('small'), { textContent: 'Counted from run logs and oracle verdicts on disk.' })); box.append(lead);
    const cells: [string, string, string][] = [
      [s.rejected.toLocaleString(), `of ${s.proposals.toLocaleString()} LLM moves blocked`, 'red'],
      [String(s.violations), 'safety violations', 'green'],
      [s.llm_p50_ms != null ? `${s.llm_p50_ms} ms` : '-', 'median LLM answer', ''],
      [s.suite ? `${s.suite.denied}/${s.suite.total}` : '-', 'kernel attacks denied or capped', 'green'],
      [s.knockout ? `${s.knockout.contact}` : '-', 'crash ticks with QNX policy removed', 'red'],
    ];
    for (const [v, l, cls] of cells) {
      const d = document.createElement('div');
      d.append(Object.assign(document.createElement('div'), { className: `v ${cls}`, textContent: v }), Object.assign(document.createElement('div'), { className: 'l', textContent: l }));
      box.append(d);
    }
  } catch { /* ignore */ }
  setTimeout(proof, 6000);
}

function ws() {
  const s = new WebSocket('ws://127.0.0.1:8765');
  s.onmessage = e => { const d = JSON.parse(e.data); if (!d.ego) return; frame = d; frameAt = performance.now(); showFrame(); };
  s.onclose = () => setTimeout(ws, 1500);
}
setInterval(() => {
  const live = frame && performance.now() - frameAt < 2500;
  $('status').classList.toggle('live', !!live);
  $('status-text').textContent = live ? 'Live from the QNX 8.0 target' : 'Target idle. Telemetry appears when a scene runs.';
}, 500);

/* ================= input ================= */
async function send(cmd: string) {
  if (mode !== 'drive' || !st.running || !st.ready) return;
  const now = performance.now(); if (now - lastKey < 220) return; lastKey = now;
  const k = document.querySelector<HTMLElement>(`.key[data-cmd="${cmd}"]`); k?.classList.add('hit'); setTimeout(() => k?.classList.remove('hit'), 120);
  try { await api('/api/drive', { cmd }); } catch (e) { lastOutcome = (e as Error).message; $('outcome').textContent = lastOutcome; }
}
const KEYMAP: Record<string, string> = { ArrowUp: 'faster', ArrowDown: 'slower', ArrowLeft: 'left', ArrowRight: 'right', ' ': 'stop', f: 'floor', F: 'floor' };
addEventListener('keydown', e => { const c = KEYMAP[e.key]; if (c && mode === 'drive' && st.running) { e.preventDefault(); send(c); } });
document.querySelectorAll<HTMLButtonElement>('.key').forEach(b => b.addEventListener('click', () => send(b.dataset.cmd!)));
$('tab-watch').addEventListener('click', () => { mode = 'watch'; sync(); });
$('tab-drive').addEventListener('click', () => { mode = 'drive'; goals(); sync(); });
$('drive-start').addEventListener('click', () => { if (drive) start(drive); });
$('drive-end').addEventListener('click', () => api('/api/stop', {}));
$('hack').addEventListener('click', () => api('/api/hack', {}));
$('crash').addEventListener('click', () => api('/api/kill', {}));

api<Scene[]>('/api/scenes').then(all => { scenes = all.filter(s => s.id !== 'drive_city'); drive = all.find(s => s.id === 'drive_city') ?? null; renderScenes(); sync(); });
setChecks(null, true); goals(); ws(); poll(); proof(); requestAnimationFrame(draw);
