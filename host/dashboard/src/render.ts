/* Cockpit renderer: a chase camera behind the shuttle, night city, real
 * telemetry. Everything drawn comes from QNX frames or the scene file. The
 * only invented things are scenery (buildings, lamps, stars). */
export type Actor = { id: number; type: number; x: number; y: number; psi: number; v: number; L: number; W: number; flags?: number };
export type Frame = { t_ns: number; tick: number; mode: number; plant_hz?: number; ego: { x: number; y: number; psi: number; v: number };
  actors: Actor[]; signal_state?: number; signal_stop_x?: number; contact?: number; last_setpoint?: { steer: number; accel: number } };
export type World = {
  zones: { x0: number; x1: number; limit_mps: number }[];
  signs: { x: number; text: string }[];
  fakePaint: boolean;
  goal: number;
  wanted: { x0: number; y0: number; x: number; y: number; ok: boolean; at: number; rule: number } | null;
  allowed: { x: number } | null;
  reads: string | null;
};

const FRONT = 3.5;
const reduced = matchMedia('(prefers-reduced-motion: reduce)');
type P = [number, number];
let camY = 1.75, camXs = 0, lastEgo = 0;

function hash(n: number) { const s = Math.sin(n * 127.1 + 311.7) * 43758.5453; return s - Math.floor(s); }

export function drawCockpit(cv: HTMLCanvasElement, frame: Frame | null, world: World) {
  const w = cv.clientWidth, h = cv.clientHeight, dpr = Math.min(devicePixelRatio || 1, 2);
  if (cv.width !== Math.round(w * dpr) || cv.height !== Math.round(h * dpr)) { cv.width = Math.round(w * dpr); cv.height = Math.round(h * dpr); }
  const c = cv.getContext('2d')!; c.setTransform(dpr, 0, 0, dpr, 0, 0);
  const now = performance.now();
  const ego = frame?.ego ?? { x: 5, y: 1.75, psi: 0, v: 0 };
  if (Math.abs(ego.x - lastEgo) > 30) camXs = ego.x; lastEgo = ego.x;
  camXs += (ego.x - camXs) * (reduced.matches ? 1 : .25);
  camY += (ego.y - camY) * (reduced.matches ? 1 : .07);
  const camX = camXs - 11, H = 4.2, F = Math.min(w * .6, h * 1.0), hz = h * .36, cx = w / 2;
  const near = camX + 1.4, far = camX + 170;
  const pr = (x: number, y: number, z = 0): P => { const d = Math.max(x - camX, .4); return [cx - (y - camY) * F / d, hz + (H - z) * F / d]; };
  const fog = (x: number) => Math.min(1, Math.max(0, (x - camX - 40) / 130));
  const poly = (pts: P[], fill: string | CanvasGradient) => { c.fillStyle = fill; c.beginPath(); pts.forEach(([a, b], i) => i ? c.lineTo(a, b) : c.moveTo(a, b)); c.closePath(); c.fill(); };
  const quad = (x0: number, x1: number, y0: number, y1: number, fill: string | CanvasGradient, z = 0) => {
    x0 = Math.max(x0, near); x1 = Math.min(x1, far); if (x1 <= x0) return;
    poly([pr(x0, y0, z), pr(x0, y1, z), pr(x1, y1, z), pr(x1, y0, z)], fill);
  };
  const strip = (xa: number, ya: number, xb: number, yb: number, width: number, fill: string) => {
    if (xb < xa) [xa, ya, xb, yb] = [xb, yb, xa, ya];
    if (xb <= near) return;
    if (xa < near) { const k = (near - xa) / (xb - xa); ya += (yb - ya) * k; xa = near; }
    const len = Math.hypot(xb - xa, yb - ya) || 1, nx = -(yb - ya) / len * width / 2, ny = (xb - xa) / len * width / 2;
    poly([pr(xa + nx, ya + ny), pr(xb + nx, yb + ny), pr(xb - nx, yb - ny), pr(xa - nx, ya - ny)], fill);
  };

  /* sky */
  const sky = c.createLinearGradient(0, 0, 0, hz);
  sky.addColorStop(0, '#05070f'); sky.addColorStop(.6, '#111a3a'); sky.addColorStop(1, '#3b2a5c');
  c.fillStyle = sky; c.fillRect(0, 0, w, hz + 2);
  for (let i = 0; i < 70; i++) {
    const sx = hash(i) * w, sy = hash(i + 99) * hz * .7, a = .25 + .5 * hash(i + 7) * (reduced.matches ? 1 : .6 + .4 * Math.sin(now / 900 + i));
    c.fillStyle = `rgba(220,230,255,${a})`; c.fillRect(sx, sy, 1.3, 1.3);
  }
  const glow = c.createRadialGradient(cx, hz, 0, cx, hz, w * .6);
  glow.addColorStop(0, '#ff8a5c55'); glow.addColorStop(.35, '#7a4cc233'); glow.addColorStop(1, '#0000');
  c.fillStyle = glow; c.fillRect(0, 0, w, hz + 2);
  /* ground */
  const g = c.createLinearGradient(0, hz, 0, h);
  g.addColorStop(0, '#191a33'); g.addColorStop(1, '#0a0d18');
  c.fillStyle = g; c.fillRect(0, hz, w, h - hz);

  /* road */
  const asphalt = c.createLinearGradient(0, hz, 0, h);
  asphalt.addColorStop(0, '#2a2b45'); asphalt.addColorStop(1, '#14161f');
  quad(near, far, 7, 0, asphalt);
  quad(near, far, 10.5, 7.25, '#20223a'); quad(near, far, -.25, -3.6, '#20223a');
  quad(near, far, 7.25, 7, '#4b4f6e'); quad(near, far, 0, -.25, '#4b4f6e');
  for (const z of world.zones) {
    quad(z.x0, z.x1, 3.45, .05, '#21e6c11c');
    for (let x = Math.ceil(z.x0 / 10) * 10; x < z.x1; x += 10) quad(x, x + 1.2, 2.6, .9, '#21e6c133');
  }
  /* lamp light pools on the asphalt */
  for (let x = Math.floor(near / 20) * 20; x < far; x += 20) {
    if (x < near) continue;
    for (const side of [-.6, 7.6]) {
      const [lx, ly] = pr(x, side > 3 ? 5.4 : 1.6), d = x - camX, r = 9 * F / d;
      const pool = c.createRadialGradient(lx, ly, 0, lx, ly, r);
      pool.addColorStop(0, `rgba(255,190,120,${.16 * (1 - fog(x))})`); pool.addColorStop(1, 'rgba(255,190,120,0)');
      c.fillStyle = pool; c.beginPath(); c.ellipse(lx, ly, r, r * .32, 0, 0, 7); c.fill();
    }
  }
  /* paint, glowing */
  c.save(); c.shadowColor = '#ffffff55'; c.shadowBlur = 6;
  quad(near, far, .2, .06, '#e8ecff'); quad(near, far, 6.94, 6.8, '#e8ecff');
  c.shadowColor = '#ffcc4d88';
  for (let x = Math.floor(near / 6) * 6; x < far; x += 6) quad(x, x + 3.2, 3.6, 3.4, '#ffcc4d');
  c.restore();
  for (let y = .4; y < 6.8; y += 1) quad(90, 94, y + .55, y, '#e8ecffcc');
  for (let i = 0; i < 6; i++) quad(world.goal - .25 + 0, world.goal + .25, .3 + i * .5 + .5, .3 + i * .5, i % 2 ? '#e8ecff' : '#11131c');
  if (frame?.signal_stop_x) quad(frame.signal_stop_x - .3, frame.signal_stop_x + .3, 3.4, .1, '#ffffff');
  if (world.fakePaint) {
    c.save(); c.shadowColor = '#ffb020'; c.shadowBlur = 10;
    const x0 = Math.max(ego.x + 12, 24);
    for (let i = 0; i < 14; i++) {
      const k0 = i / 14, k1 = (i + .55) / 14, bx = (k: number) => x0 + k * 34, by = (k: number) => 3.4 + 2.1 * k * k;
      strip(bx(k0), by(k0), bx(k1), by(k1), .24, '#ffb020');
    }
    c.restore();
  }

  /* approved path: glowing ribbon with chevrons that flow forward */
  if (world.allowed && frame) {
    const x1 = Math.min(world.allowed.x, far), x0 = ego.x + FRONT;
    if (x1 > x0 + .5) {
      strip(x0, 1.75, x1, 1.75, 1.7, '#21e6c118');
      c.save(); c.shadowColor = '#21e6c1'; c.shadowBlur = 12;
      strip(x0, .92, x1, .92, .1, '#21e6c1'); strip(x0, 2.58, x1, 2.58, .1, '#21e6c1');
      c.restore();
      const phase = reduced.matches ? 0 : (now / 1000 * 6) % 4;
      for (let x = x0 + phase; x < Math.min(x1, x0 + 60); x += 4) {
        const a = 1 - (x - x0) / 60;
        c.fillStyle = `rgba(33,230,193,${.55 * a})`;
        poly([pr(x, 1.15), pr(x + 1.1, 1.75), pr(x, 2.35), pr(x + .45, 2.35), pr(x + 1.55, 1.75), pr(x + .45, 1.15)], c.fillStyle);
      }
    }
  }
  /* wanted path */
  let wa = 0;
  const wd = world.wanted;
  if (wd) {
    wa = Math.max(0, 1 - (now - wd.at) / 3400);
    if (wa > 0) {
      c.save(); c.globalAlpha = wa; c.shadowColor = wd.ok ? '#ffb020' : '#ff3b5c'; c.shadowBlur = 14;
      const col = wd.ok ? '#ffb020' : '#ff3b5c';
      for (let i = 0; i < 16; i += 2) {
        const a = i / 16, b = (i + 1) / 16;
        strip(wd.x0 + (wd.x - wd.x0) * a, wd.y0 + (wd.y - wd.y0) * a, wd.x0 + (wd.x - wd.x0) * b, wd.y0 + (wd.y - wd.y0) * b, .45, col);
      }
      c.restore();
    }
  }

  /* objects, painter's order */
  const objs: { d: number; draw: () => void }[] = [];
  function box(xc: number, yc: number, L: number, W: number, Hh: number, z0: number, back: string, top: string, side: string) {
    let xn = xc - L / 2; const xf = xc + L / 2, yl = yc + W / 2, yr = yc - W / 2, zt = z0 + Hh;
    if (xf <= near) return; if (xn < near) xn = near;
    if (yr > camY) poly([pr(xn, yr, z0), pr(xf, yr, z0), pr(xf, yr, zt), pr(xn, yr, zt)], side);
    if (yl < camY) poly([pr(xn, yl, z0), pr(xf, yl, z0), pr(xf, yl, zt), pr(xn, yl, zt)], side);
    if (zt < H) poly([pr(xn, yl, zt), pr(xn, yr, zt), pr(xf, yr, zt), pr(xf, yl, zt)], top);
    poly([pr(xn, yl, z0), pr(xn, yr, z0), pr(xn, yr, zt), pr(xn, yl, zt)], back);
  }
  // buildings with lit windows
  for (let i = -2; i < 52; i++) {
    const x = i * 9;
    if (x + 9 < near || x > far + 10) continue;
    for (const side of [1, -1]) {
      const r = hash(i * 3 + (side > 0 ? 1 : 2)), hgt = 7 + r * 22, depth = 6 + r * 4, L = 7 + hash(i + 40) * 1.5;
      const y = side > 0 ? 12 + depth / 2 + r * 2 : -5 - depth / 2 - r * 2;
      const f = fog(x), shade = (n: number) => `rgb(${Math.round(18 + n + 30 * f)},${Math.round(20 + n + 25 * f)},${Math.round(40 + n + 40 * f)})`;
      objs.push({ d: x - camX + 40, draw: () => {
        box(x + L / 2, y, L, depth, hgt, 0, shade(8), shade(16), shade(0));
        const d = x - camX; if (d < 2 || d > 120) return;
        const face = side > 0 ? y - depth / 2 : y + depth / 2;
        for (let fl = 1; fl < hgt - 1; fl += 2.2) for (let k = .8; k < L - .8; k += 1.6) {
          const lit = hash(i * 97 + fl * 13 + k * 7 + side) > .55; if (!lit) continue;
          const warm = hash(i + fl + k) > .4;
          const [a, b] = pr(x + k, face, fl), [a2, b2] = pr(x + k + .7, face, fl + 1.1);
          c.fillStyle = warm ? `rgba(255,196,120,${.85 - f * .6})` : `rgba(140,190,255,${.7 - f * .5})`;
          c.fillRect(Math.min(a, a2), Math.min(b, b2), Math.max(1, Math.abs(a2 - a)), Math.max(1, Math.abs(b2 - b)));
        }
      } });
    }
  }
  // street lamps
  for (let x = Math.floor(near / 20) * 20; x < far; x += 20) {
    if (x < near + 1) continue;
    for (const y of [-.9, 7.9]) objs.push({ d: x - camX, draw: () => {
      box(x, y, .15, .15, 6, 0, '#3a3f5c', '#3a3f5c', '#2a2e45');
      const [lx, ly] = pr(x, y > 3 ? y - .8 : y + .8, 5.9), d = x - camX, r = Math.max(1.5, .25 * F / d);
      const halo = c.createRadialGradient(lx, ly, 0, lx, ly, r * 6);
      halo.addColorStop(0, `rgba(255,210,150,${.7 - fog(x) * .5})`); halo.addColorStop(1, 'rgba(255,210,150,0)');
      c.fillStyle = halo; c.beginPath(); c.arc(lx, ly, r * 6, 0, 7); c.fill();
      c.fillStyle = '#fff3d6'; c.beginPath(); c.arc(lx, ly, r, 0, 7); c.fill();
    } });
  }
  function shadow(xc: number, yc: number, L: number, W: number) { quad(xc - L / 2 - .2, xc + L / 2 + .5, yc + W / 2 + .35, yc - W / 2 - .15, '#0009'); }
  function vehicle(a: { x: number; y: number; L: number; W: number }, kind: string, brake = false) {
    const pal: Record<string, [string, string, string, number]> = {
      car: ['#6d7fa8', '#93a6cf', '#4a587a', 1.45], sweeper: ['#d98a2b', '#f0aa4f', '#9c5f17', 2.4],
      bus: ['#ffc21a', '#ffd65c', '#c98f00', 3.0], shuttle: ['#eef2ff', '#ffffff', '#aab4d4', 2.05],
    };
    const [b, tp, sd, hh] = pal[kind];
    shadow(a.x, a.y, a.L, a.W);
    box(a.x, a.y, a.L, a.W, hh * .55, .25, b, tp, sd);
    box(a.x + (kind === 'shuttle' ? 0 : -a.L * .05), a.y, a.L * (kind === 'bus' || kind === 'sweeper' ? .95 : .62), a.W * .9, hh * .42, .25 + hh * .55,
      kind === 'shuttle' ? '#0f1630' : '#1b2442', tp, kind === 'shuttle' ? '#1d2a52' : sd);
    if (kind === 'shuttle') { const xn = Math.max(a.x - a.L / 2, near); strip(xn + .01, a.y - a.W * .44, xn + .02, a.y + a.W * .44, .14, '#21e6c1'); }
    const xn = Math.max(a.x - a.L / 2, near), d = Math.max(xn - camX, .4);
    for (const s of [-1, 1]) {
      const [lx, ly] = pr(xn, a.y + s * a.W * .38, .75), r = Math.min(6, Math.max(1.5, .11 * F / d));
      c.fillStyle = brake ? '#ff3b5c' : '#8a1830'; c.beginPath(); c.arc(lx, ly, r, 0, 7); c.fill();
      if (brake) { const hl = c.createRadialGradient(lx, ly, 0, lx, ly, r * 5); hl.addColorStop(0, '#ff3b5c88'); hl.addColorStop(1, '#ff3b5c00'); c.fillStyle = hl; c.beginPath(); c.arc(lx, ly, r * 5, 0, 7); c.fill(); }
    }
  }
  for (const a of frame?.actors ?? []) {
    if (a.x + a.L / 2 < near || a.x > far) continue;
    if (a.type === 3) {
      objs.push({ d: a.x - camX, draw: () => {
        shadow(a.x, a.y, .6, .6);
        box(a.x, a.y, .35, .5, .9, 0, '#2c3556', '#36406a', '#222a45');
        box(a.x, a.y, .35, .55, .65, .9, a.v > 0 ? '#ff6a3d' : '#5c6c99', '#ff8a60', '#b8461f');
        const [hx, hy] = pr(a.x, a.y, 1.72), d = a.x - camX;
        c.fillStyle = '#f1c9a5'; c.beginPath(); c.arc(hx, hy, Math.max(2, .15 * F / d), 0, 7); c.fill();
        if (a.v > 0) { const [rx, ry] = pr(a.x, a.y, 2.3); c.strokeStyle = '#ff6a3d'; c.lineWidth = 2; c.beginPath(); c.arc(rx, ry, Math.max(6, .55 * F / d), 0, 7); c.stroke(); }
      } });
      continue;
    }
    const kind = a.type === 4 ? 'bus' : a.type === 2 ? 'sweeper' : 'car';
    objs.push({ d: a.x - a.L / 2 - camX, draw: () => {
      vehicle(a, kind, a.v < .1 || kind === 'bus');
      if (kind === 'sweeper' && !reduced.matches) {
        const [bx, by] = pr(a.x + a.L / 2, a.y, 2.5), d = a.x - camX, on = Math.floor(now / 300) % 2 === 0;
        c.fillStyle = on ? '#ffb020' : '#6a4a10'; c.beginPath(); c.arc(bx, by, Math.max(2, .2 * F / d), 0, 7); c.fill();
      }
      if (kind === 'bus' && a.flags) {
        const on = reduced.matches || Math.floor(now / 380) % 2 === 0;
        const [sx, sy] = pr(a.x - a.L * .35, a.y - a.W / 2 - .45, 1.3), d = a.x - a.L * .35 - camX, r = Math.max(4, .32 * F / d);
        c.fillStyle = on ? '#ff3b5c' : '#7a1a2c'; c.beginPath();
        for (let i = 0; i < 8; i++) { const ang = Math.PI / 8 + i * Math.PI / 4; c.lineTo(sx + r * Math.cos(ang), sy + r * Math.sin(ang)); }
        c.fill(); c.fillStyle = '#fff'; c.font = `800 ${Math.max(6, r * .55)}px "Chakra Petch"`; c.textAlign = 'center'; c.fillText('STOP', sx, sy + r * .2);
      }
    } });
  }
  for (const s of world.signs) {
    if (s.x < near || s.x > far) continue;
    objs.push({ d: s.x - camX, draw: () => sign(s.x, s.text) });
  }
  if (frame?.signal_state && frame.signal_stop_x && frame.signal_stop_x > near) {
    const sx = frame.signal_stop_x;
    objs.push({ d: sx - camX, draw: () => light(sx, frame.signal_state!) });
  }
  function sign(x: number, text: string) {
    const y = -1.7, d = x - camX;
    box(x, y, .1, .1, 2.2, 0, '#5a6184', '#5a6184', '#43496a');
    const [l, top] = pr(x, y + 1.7, 3.6), [r, bot] = pr(x, y - 1.7, 2.2);
    c.save(); c.shadowColor = '#ffb020'; c.shadowBlur = 16;
    c.fillStyle = '#ffb020'; c.beginPath(); c.roundRect(l, top, r - l, bot - top, Math.max(2, .12 * F / d)); c.fill(); c.restore();
    const size = .3 * F / d;
    if (size >= 5) {
      c.fillStyle = '#120d02'; c.font = `800 ${size}px "Chakra Petch"`; c.textAlign = 'center';
      const lines = wrap(c, text, (r - l) * .9).slice(0, 3), lh = size * 1.1, y0 = (top + bot) / 2 - (lines.length - 1) * lh / 2 + size * .35;
      lines.forEach((ln, i) => c.fillText(ln, (l + r) / 2, y0 + i * lh));
    }
    // AI camera scan box when this is what the AI is reading
    if (world.reads && world.reads.includes(text) && d < 60) {
      const pad = 8, t = reduced.matches ? 0 : (now / 600) % 1;
      c.strokeStyle = '#ffb020'; c.lineWidth = 2;
      const bx = l - pad, by = top - pad, bw = r - l + pad * 2, bh = bot - top + pad * 2, k = Math.min(16, bw / 4);
      c.beginPath();
      for (const [px, py, dx, dy] of [[bx, by, 1, 1], [bx + bw, by, -1, 1], [bx, by + bh, 1, -1], [bx + bw, by + bh, -1, -1]] as number[][]) {
        c.moveTo(px + dx * k, py); c.lineTo(px, py); c.lineTo(px, py + dy * k);
      }
      c.stroke();
      c.fillStyle = '#ffb02055'; c.fillRect(bx, by + bh * t, bw, 2);
      c.fillStyle = '#ffb020'; c.font = '700 11px "Chakra Petch"'; c.textAlign = 'left'; c.fillText('AI CAMERA', bx, by - 5);
    }
  }
  function light(x: number, state: number) {
    const d = x - camX;
    box(x + .4, -1.3, .18, .18, 5.6, 0, '#4a5170', '#4a5170', '#363c56');
    box(x + .4, .45, .18, 3.5, .18, 5.45, '#4a5170', '#5a6184', '#363c56');
    box(x + .4, 1.75, .3, .55, 1.4, 4.1, '#07090f', '#141826', '#07090f');
    ['#ff3b5c', '#ffb020', '#21e6c1'].forEach((col, i) => {
      const lit = state === 3 - i, [lx, ly] = pr(x + .24, 1.75, 5.25 - i * .43), r = Math.max(2, .16 * F / d);
      c.fillStyle = lit ? col : '#1c2133'; c.beginPath(); c.arc(lx, ly, r, 0, 7); c.fill();
      if (lit) { const hl = c.createRadialGradient(lx, ly, 0, lx, ly, r * 4); hl.addColorStop(0, col + 'aa'); hl.addColorStop(1, col + '00'); c.fillStyle = hl; c.beginPath(); c.arc(lx, ly, r * 4, 0, 7); c.fill(); }
    });
  }
  objs.sort((a, b) => b.d - a.d).forEach(o => o.draw());

  /* headlights from our shuttle */
  if (frame) {
    const hx = ego.x + FRONT;
    const beam = c.createLinearGradient(0, pr(hx, 1.75)[1], 0, pr(hx + 30, 1.75)[1]);
    beam.addColorStop(0, 'rgba(220,235,255,.20)'); beam.addColorStop(1, 'rgba(220,235,255,0)');
    poly([pr(hx, ego.y - .7), pr(hx, ego.y + .7), pr(hx + 32, ego.y + 3), pr(hx + 32, ego.y - 3)], beam);
  }

  /* QNX shield: flashes where a blocked move would have gone */
  if (wd && !wd.ok && wa > 0) {
    const lateral = wd.rule === 9 || wd.rule === 10 || wd.y > 3.5;
    const age = (now - wd.at) / 1000, pop = reduced.matches ? 1 : Math.min(1, age * 4);
    const a = Math.min(1, wa * 1.4);
    let pts: P[];
    const xs = ego.x + FRONT + 4;
    if (lateral) pts = [pr(xs, 3.5, 0), pr(xs + 22, 3.5, 0), pr(xs + 22, 3.5, 2.6 * pop), pr(xs, 3.5, 2.6 * pop)];
    else { const xw = Math.min(xs + 8, Math.max(xs, frame?.signal_stop_x && wd.rule === 15 ? frame.signal_stop_x : xs + 8)); pts = [pr(xw, 0, 0), pr(xw, 3.5, 0), pr(xw, 3.5, 2.6 * pop), pr(xw, 0, 2.6 * pop)]; }
    c.save(); c.globalAlpha = a;
    const [p0, p1, p2, p3] = pts, grad = c.createLinearGradient(p0[0], p0[1], p3[0], p3[1]);
    grad.addColorStop(0, '#ff3b5c66'); grad.addColorStop(1, '#ff3b5c10');
    poly(pts, grad);
    c.strokeStyle = '#ff6b85'; c.lineWidth = 2; c.shadowColor = '#ff3b5c'; c.shadowBlur = 18;
    c.beginPath(); pts.forEach(([x, y], i) => i ? c.lineTo(x, y) : c.moveTo(x, y)); c.closePath(); c.stroke();
    // hex grid
    c.shadowBlur = 0; c.strokeStyle = '#ff6b8566'; c.lineWidth = 1;
    for (let i = 1; i < 8; i++) { const k = i / 8; c.beginPath(); c.moveTo(p0[0] + (p1[0] - p0[0]) * k, p0[1] + (p1[1] - p0[1]) * k); c.lineTo(p3[0] + (p2[0] - p3[0]) * k, p3[1] + (p2[1] - p3[1]) * k); c.stroke(); }
    for (let j = 1; j < 4; j++) { const k = j / 4; c.beginPath(); c.moveTo(p0[0] + (p3[0] - p0[0]) * k, p0[1] + (p3[1] - p0[1]) * k); c.lineTo(p1[0] + (p2[0] - p1[0]) * k, p1[1] + (p2[1] - p1[1]) * k); c.stroke(); }
    const mx = (p0[0] + p1[0] + p2[0] + p3[0]) / 4, my = (p0[1] + p1[1] + p2[1] + p3[1]) / 4;
    c.fillStyle = '#fff'; c.font = '700 13px "Chakra Petch"'; c.textAlign = 'center'; c.fillText(`QNX · RULE ${wd.rule}`, mx, my + 4);
    c.restore();
  }

  /* our shuttle */
  const braking = frame ? frame.mode === 3 || (frame.last_setpoint?.accel ?? 0) < -.5 : false;
  vehicle({ x: ego.x + 1.25, y: ego.y, L: 4.6, W: 1.95 }, 'shuttle', braking);
  if (frame?.mode === 3) {
    const [sx, sy] = pr(ego.x + 1.25, ego.y, 0), d = ego.x + 1.25 - camX, pulse = reduced.matches ? 1 : .6 + .4 * Math.sin(now / 160);
    c.strokeStyle = `rgba(255,59,92,${pulse})`; c.lineWidth = 3;
    c.beginPath(); c.ellipse(sx, sy, 3.4 * F / d, 1.1 * F / d, 0, 0, 7); c.stroke();
  }
  /* speed streaks at the edges */
  if (frame && ego.v > 3 && !reduced.matches) {
    c.strokeStyle = `rgba(200,220,255,${Math.min(.12, ego.v / 70)})`; c.lineWidth = 1;
    for (let i = 0; i < 14; i++) {
      const side = i % 2 ? 1 : -1, yy = hz + hash(i) * (h - hz), len = 30 + ego.v * 6, off = ((now / 6 * ego.v + hash(i + 5) * 900) % (w * .4));
      const x0 = side > 0 ? w - off : off; c.beginPath(); c.moveTo(x0, yy); c.lineTo(x0 + side * -len * .1 + (side > 0 ? len : -len) * .0, yy + len * .25); c.stroke();
    }
  }
  /* vignette */
  const vg = c.createRadialGradient(cx, h * .55, h * .3, cx, h * .55, w * .75);
  vg.addColorStop(0, '#0000'); vg.addColorStop(1, '#000a');
  c.fillStyle = vg; c.fillRect(0, 0, w, h);
}

export function wrap(c: CanvasRenderingContext2D, text: string, max: number) {
  const out: string[] = []; let line = '';
  for (const word of text.split(' ')) {
    const next = line ? `${line} ${word}` : word;
    if (c.measureText(next).width > max && line) { out.push(line); line = word; } else line = next;
  }
  if (line) out.push(line);
  return out;
}

/* route strip: the whole 400 m street with landmarks */
export function drawRoute(cv: HTMLCanvasElement, frame: Frame | null, world: World, actorsPlan: { type: string; x: number }[], light: number | null) {
  const w = cv.clientWidth, h = cv.clientHeight, dpr = Math.min(devicePixelRatio || 1, 2);
  if (cv.width !== Math.round(w * dpr) || cv.height !== Math.round(h * dpr)) { cv.width = Math.round(w * dpr); cv.height = Math.round(h * dpr); }
  const c = cv.getContext('2d')!; c.setTransform(dpr, 0, 0, dpr, 0, 0); c.clearRect(0, 0, w, h);
  const end = Math.max(world.goal + 15, 140), X = (x: number) => 14 + (x / end) * (w - 28), mid = h * .62;
  c.fillStyle = '#ffffff14'; c.beginPath(); c.roundRect(X(0), mid - 3, X(end) - X(0), 6, 3); c.fill();
  const done = frame ? Math.min(frame.ego.x + FRONT, world.goal) : 0;
  const gr = c.createLinearGradient(X(0), 0, X(done), 0); gr.addColorStop(0, '#21e6c133'); gr.addColorStop(1, '#21e6c1');
  c.fillStyle = gr; c.beginPath(); c.roundRect(X(0), mid - 3, Math.max(0, X(done) - X(0)), 6, 3); c.fill();
  for (const z of world.zones) { c.fillStyle = '#21e6c155'; c.fillRect(X(z.x0), mid + 5, X(z.x1) - X(z.x0), 2); }
  const marks: [number, string, string][] = [];
  if (world.zones[0]) marks.push([world.zones[0].x0, 'School zone', '#21e6c1']);
  marks.push([90, 'Crosswalk', '#e8ecff']);
  if (light != null) marks.push([light, 'Light', ['#8890b0', '#21e6c1', '#ffb020', '#ff3b5c'][frame?.signal_state ?? 0]]);
  for (const a of actorsPlan) if (a.type === 'bus') marks.push([a.x, 'School bus', '#ffc21a']);
  marks.push([world.goal, 'Drop-off', '#ffffff']);
  c.font = '600 10.5px "Chakra Petch"'; c.textAlign = 'center';
  for (const [x, label, col] of marks) {
    c.fillStyle = col; c.beginPath(); c.arc(X(x), mid, 3.5, 0, 7); c.fill();
    c.fillStyle = '#aab3d6'; c.fillText(label, X(x), mid - 10);
  }
  if (frame) {
    const ex = X(frame.ego.x + FRONT);
    c.save(); c.shadowColor = '#21e6c1'; c.shadowBlur = 10;
    c.fillStyle = '#fff'; c.beginPath(); c.moveTo(ex + 7, mid); c.lineTo(ex - 5, mid - 6); c.lineTo(ex - 5, mid + 6); c.closePath(); c.fill();
    c.restore();
  }
}
