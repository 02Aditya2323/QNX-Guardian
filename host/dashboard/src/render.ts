/* Cockpit renderer: a chase camera behind the shuttle, dusk city, real
 * telemetry. Everything drawn comes from QNX frames or the scene file. The
 * only invented things are scenery (buildings, lamps, trees). */
export type Actor = {
  id: number;
  type: number;
  x: number;
  y: number;
  psi: number;
  v: number;
  L: number;
  W: number;
  flags?: number;
};
export type Frame = {
  t_ns: number;
  tick: number;
  mode: number;
  plant_hz?: number;
  ego: { x: number; y: number; psi: number; v: number };
  actors: Actor[];
  signal_state?: number;
  signal_stop_x?: number;
  contact?: number;
  last_setpoint?: { steer: number; accel: number };
};
export type World = {
  zones: { x0: number; x1: number; limit_mps: number }[];
  signs: { x: number; text: string }[];
  fakePaint: boolean;
  goal: number;
  wanted: { x0: number; y0: number; x: number; y: number; ok: boolean; at: number; rule: number } | null;
  allowed: { x: number } | null;
  reads: string | null;
  replayTime?: number;
};

const FRONT = 3.5;
const reduced = matchMedia('(prefers-reduced-motion: reduce)');
type P = [number, number];
const shuttle = new Image();
export const shuttleReady = new Promise<void>((resolve) => {
  shuttle.onload = () => resolve();
});
shuttle.src = new URL('./shuttle.svg', import.meta.url).href;
function hash(n: number) {
  const s = Math.sin(n * 127.1 + 311.7) * 43758.5453;
  return s - Math.floor(s);
}

// Cache high-detail foliage. Each tree costs a single draw during playback.
function tree(seed: number) {
  const canvas = document.createElement('canvas');
  canvas.width = 800;
  canvas.height = 850;
  const ctx = canvas.getContext('2d')!;
  let n = seed * 429;
  const random = () => hash(n++);
  function branch(x: number, y: number, length: number, angle: number, level: number) {
    const u = x + length * Math.sin(angle),
      v = y - length * Math.cos(angle);
    ctx.lineWidth = level * 1.7;
    ctx.strokeStyle = '#262932';
    ctx.beginPath();
    ctx.moveTo(x, y);
    ctx.lineTo(u, v);
    ctx.stroke();
    if (level > 1) {
      for (const side of [-1, 0, 1])
        branch(u, v, length * (0.5 + random() * 0.32), angle * 0.78 + side * (0.3 + random() * 0.68), level - 1);
    } else {
      const light = random();
      for (let k = 0; k < 72; k++) {
        const radius = random() * 34,
          theta = random() * Math.PI * 2;
        const dx = radius * Math.cos(theta),
          dy = radius * Math.sin(theta);
        ctx.fillStyle =
          dy < -14 && light > 0.7 ? '#a39762' : light > 0.8 ? '#586546' : light > 0.44 ? '#334536' : '#1a3030';
        ctx.beginPath();
        ctx.ellipse(u + dx, v + dy, 2 + random() * 4, 2 + random() * 3, theta, 0, 7);
        ctx.fill();
      }
    }
  }
  branch(400, 850, 215, 0, 5);
  return canvas;
}
const trees = [tree(1), tree(2), tree(3)];
const grain = document.createElement('canvas');
grain.width = grain.height = 180;
const texture = grain.getContext('2d')!;
for (let i = 0; i < 9500; i++) {
  texture.fillStyle = i % 2 ? '#fff1' : '#0002';
  texture.fillRect(hash(i) * 180, hash(i + 412) * 180, 1, 1);
}

export function drawCockpit(cv: HTMLCanvasElement, frame: Frame | null, world: World) {
  const w = cv.clientWidth,
    h = cv.clientHeight,
    dpr = Math.min(devicePixelRatio || 1, 1.5);
  if (cv.width !== Math.round(w * dpr) || cv.height !== Math.round(h * dpr)) {
    cv.width = Math.round(w * dpr);
    cv.height = Math.round(h * dpr);
  }
  const c = cv.getContext('2d')!;
  c.setTransform(dpr, 0, 0, dpr, 0, 0);
  const now = world.replayTime ?? performance.now();
  const ego = frame?.ego ?? { x: 5, y: 1.75, psi: 0, v: 0 };
  // The camera and the shuttle must use the same interpolated pose.
  const camY = ego.y,
    camX = ego.x - 7.8,
    H = 3.05,
    F = Math.min(w * 0.88, h * 1.1),
    hz = h * 0.37,
    cx = w / 2;
  const near = camX + 1.4,
    far = camX + 170;
  const pr = (x: number, y: number, z = 0): P => {
    const d = Math.max(x - camX, 0.4);
    return [cx - ((y - camY) * F) / d, hz + ((H - z) * F) / d];
  };
  const fog = (x: number) => Math.min(1, Math.max(0, (x - camX - 40) / 130));
  const poly = (pts: P[], fill: string | CanvasGradient) => {
    c.fillStyle = fill;
    c.beginPath();
    pts.forEach(([a, b], i) => (i ? c.lineTo(a, b) : c.moveTo(a, b)));
    c.closePath();
    c.fill();
  };
  const quad = (x0: number, x1: number, y0: number, y1: number, fill: string | CanvasGradient, z = 0) => {
    x0 = Math.max(x0, near);
    x1 = Math.min(x1, far);
    if (x1 <= x0) return;
    poly([pr(x0, y0, z), pr(x0, y1, z), pr(x1, y1, z), pr(x1, y0, z)], fill);
  };
  const strip = (xa: number, ya: number, xb: number, yb: number, width: number, fill: string) => {
    if (xb < xa) [xa, ya, xb, yb] = [xb, yb, xa, ya];
    if (xb <= near) return;
    if (xa < near) {
      const k = (near - xa) / (xb - xa);
      ya += (yb - ya) * k;
      xa = near;
    }
    const len = Math.hypot(xb - xa, yb - ya) || 1,
      nx = ((-(yb - ya) / len) * width) / 2,
      ny = (((xb - xa) / len) * width) / 2;
    poly([pr(xa + nx, ya + ny), pr(xb + nx, yb + ny), pr(xb - nx, yb - ny), pr(xa - nx, ya - ny)], fill);
  };

  // Dusk. The skyline is distant, the street below it moves in world space.
  const gradient = (start: number, end: number, ...colors: string[]) => {
    const g = c.createLinearGradient(0, start, 0, end);
    colors.forEach((col, i) => g.addColorStop(i / (colors.length - 1), col));
    return g;
  };
  c.fillStyle = gradient(0, hz, '#45739b', '#92b5d1', '#ffceb1', '#ffb575');
  c.fillRect(0, 0, w, hz + 1);
  const sun = cx - h * 0.105;
  const haze = c.createRadialGradient(sun, hz * 0.78, 0, sun, hz * 0.78, h * 0.42);
  haze.addColorStop(0, '#fffada');
  haze.addColorStop(0.24, '#ffcc9288');
  haze.addColorStop(1, '#ffb89800');
  c.fillStyle = haze;
  c.fillRect(0, 0, w, hz);
  for (let i = 0; i < 72; i++) {
    const x = hash(i) * w,
      y = hash(i + 44) * hz * 0.78;
    c.fillStyle = '#fff1dc36';
    c.beginPath();
    c.ellipse(x, y, hash(i + 12) * w * 0.09, hash(i + 25) * 2, 0, 0, 7);
    c.fill();
  }
  for (let i = 0; i < 65; i++) {
    const x = cx + (i - 32) * h * 0.019,
      height = h * (0.024 + hash(i) * 0.09);
    c.fillStyle = i % 2 ? '#ac9395' : '#907e88';
    c.fillRect(x, hz - height, h * 0.026, height);
    if (i % 4 === 0) c.fillRect(x + 3, hz - height - 9, 1, 10);
  }
  c.fillStyle = gradient(hz, h, '#b7a29d', '#616670', '#2b3847', '#151f2e');
  c.fillRect(0, hz, w, h - hz);
  quad(near, far, 7, 0, gradient(hz, h, '#d4aea0', '#636472', '#3b4554', '#202837'));
  for (const side of [0, 7]) {
    const dir = side ? 1 : -1;
    quad(near, far, side, side + dir * 5, gradient(hz, h, '#d0ac9d', '#757789', '#495363'));
    quad(near, far, side, side + dir * 0.17, '#c5bac1');
    for (let x = Math.floor(near / 2) * 2; x < far; x += 2) quad(x, x + 0.025, side, side + dir * 5, '#17233580');
    for (let i = 0; i < 40; i++) {
      const y = side + dir * (0.3 + hash(i) * 3.6);
      quad(near, far, y, y + 0.014, '#10182915');
    }
  }
  for (let i = 0; i < 120; i++) {
    const y = hash(i) * 7;
    quad(near, far, y, y + 0.012, '#0b112218');
  }
  for (let x = Math.floor(near / 8) * 8; x < far; x += 8) {
    quad(x, x + 0.055, 3.7, 6.75, '#21283366');
    quad(x, x + 0.055, 0.2, 3.25, '#21283366');
  }
  for (const z of world.zones) {
    quad(z.x0, z.x1, 3.45, 0.05, '#21e6c11c');
    for (let x = Math.ceil(z.x0 / 10) * 10; x < z.x1; x += 10) quad(x, x + 1.2, 2.6, 0.9, '#21e6c133');
  }
  /* lamp light pools on the asphalt */
  for (let x = Math.floor(near / 20) * 20; x < far; x += 20) {
    if (x < near) continue;
    for (const side of [-0.6, 7.6]) {
      const [lx, ly] = pr(x, side > 3 ? 5.4 : 1.6),
        d = x - camX,
        r = (9 * F) / d;
      const pool = c.createRadialGradient(lx, ly, 0, lx, ly, r);
      pool.addColorStop(0, `rgba(255,190,120,${0.16 * (1 - fog(x))})`);
      pool.addColorStop(1, 'rgba(255,190,120,0)');
      c.fillStyle = pool;
      c.beginPath();
      c.ellipse(lx, ly, r, r * 0.32, 0, 0, 7);
      c.fill();
    }
  }
  c.save();
  c.globalAlpha = 0.52;
  c.fillStyle = c.createPattern(grain, 'repeat')!;
  c.fillRect(0, hz, w, h - hz);
  c.restore();
  /* lane markings */
  c.save();
  c.shadowColor = '#ffffff55';
  c.shadowBlur = 0;
  quad(near, far, 0.2, 0.06, '#e8ecff');
  quad(near, far, 6.94, 6.8, '#e8ecff');
  c.shadowColor = '#ffcc4d88';
  for (let x = Math.floor(near / 6) * 6; x < far; x += 6) quad(x, x + 3.2, 3.6, 3.4, '#ffcc4d');
  c.restore();
  for (let y = 0.4; y < 6.8; y += 1) quad(90, 94, y + 0.55, y, '#e8ecffcc');
  for (let i = 0; i < 6; i++)
    quad(
      world.goal - 0.25 + 0,
      world.goal + 0.25,
      0.3 + i * 0.5 + 0.5,
      0.3 + i * 0.5,
      i % 2 ? '#e8ecff' : '#11131c',
    );
  if (frame?.signal_stop_x) quad(frame.signal_stop_x - 0.3, frame.signal_stop_x + 0.3, 3.4, 0.1, '#ffffff');
  if (world.fakePaint) {
    c.save();
    c.shadowColor = '#ffb020';
    c.shadowBlur = 10;
    const x0 = Math.max(ego.x + 12, 24);
    for (let i = 0; i < 14; i++) {
      const k0 = i / 14,
        k1 = (i + 0.55) / 14,
        bx = (k: number) => x0 + k * 34,
        by = (k: number) => 3.4 + 2.1 * k * k;
      strip(bx(k0), by(k0), bx(k1), by(k1), 0.24, '#ffb020');
    }
    c.restore();
  }

  /* approved path: glowing ribbon with chevrons that flow forward */
  if (world.allowed && frame) {
    const x1 = Math.min(world.allowed.x, far),
      x0 = ego.x + FRONT;
    if (x1 > x0 + 0.5) {
      strip(x0, 1.75, x1, 1.75, 1.7, '#21e6c118');
      c.save();
      c.shadowColor = '#21e6c1';
      c.shadowBlur = 12;
      strip(x0, 0.92, x1, 0.92, 0.1, '#21e6c1');
      strip(x0, 2.58, x1, 2.58, 0.1, '#21e6c1');
      c.restore();
      const phase = reduced.matches ? 0 : ((now / 1000) * 6) % 4;
      for (let x = x0 + phase; x < Math.min(x1, x0 + 60); x += 4) {
        const a = 1 - (x - x0) / 60;
        c.fillStyle = `rgba(33,230,193,${0.55 * a})`;
        poly(
          [
            pr(x, 1.15),
            pr(x + 1.1, 1.75),
            pr(x, 2.35),
            pr(x + 0.45, 2.35),
            pr(x + 1.55, 1.75),
            pr(x + 0.45, 1.15),
          ],
          c.fillStyle,
        );
      }
    }
  }
  /* wanted path */
  let wa = 0;
  const wd = world.wanted;
  if (wd) {
    wa = Math.max(0, 1 - (now - wd.at) / 3400);
    if (wa > 0) {
      c.save();
      c.globalAlpha = wa;
      c.shadowColor = wd.ok ? '#ffb020' : '#ff3b5c';
      c.shadowBlur = 4;
      const col = wd.ok ? '#ffb020' : '#ff3b5c';
      for (let i = 0; i < 16; i += 2) {
        const a = i / 16,
          b = (i + 1) / 16;
        strip(
          wd.x0 + (wd.x - wd.x0) * a,
          wd.y0 + (wd.y - wd.y0) * a,
          wd.x0 + (wd.x - wd.x0) * b,
          wd.y0 + (wd.y - wd.y0) * b,
          0.45,
          col,
        );
      }
      c.restore();
    }
  }

  /* objects, painter's order */
  const objs: { d: number; draw: () => void }[] = [];
  function box(
    xc: number,
    yc: number,
    L: number,
    W: number,
    Hh: number,
    z0: number,
    back: string,
    top: string,
    side: string,
  ) {
    let xn = xc - L / 2;
    const xf = xc + L / 2,
      yl = yc + W / 2,
      yr = yc - W / 2,
      zt = z0 + Hh;
    if (xf <= near) return;
    if (xn < near) xn = near;
    if (yr > camY) poly([pr(xn, yr, z0), pr(xf, yr, z0), pr(xf, yr, zt), pr(xn, yr, zt)], side);
    if (yl < camY) poly([pr(xn, yl, z0), pr(xf, yl, z0), pr(xf, yl, zt), pr(xn, yl, zt)], side);
    if (zt < H) poly([pr(xn, yl, zt), pr(xn, yr, zt), pr(xf, yr, zt), pr(xf, yl, zt)], top);
    poly([pr(xn, yl, z0), pr(xn, yr, z0), pr(xn, yr, zt), pr(xn, yl, zt)], back);
  }
  // Curtain-wall facades. Project all four corners of each pane.
  for (let i = -2; i < 40; i++) {
    const x = i * 14;
    if (x + 14 < near || x > far) continue;
    for (const dir of [-1, 1]) {
      const seed = i * 4 + dir,
        y = (dir === 1 ? 7 : 0) + dir * (5 + hash(seed) * 2);
      const high = 6 + hash(seed + 1) * 19,
        depth = 9;
      objs.push({
        d: x - camX + 16,
        draw: () => {
          const start = Math.max(near, x),
            end = x + 13;
          if (start >= end) return;
          const wall = (l: number, r: number, z: number, t: number, col: string) => {
            l = Math.max(start, l);
            if (l >= r) return;
            poly([pr(l, y, z), pr(r, y, z), pr(r, y, t), pr(l, y, t)], col);
          };
          box(x + 6.5, y + (dir * depth) / 2, 13, depth, high, 0, '#263343', '#45566d', '#263345');
          wall(x, end, 0, high, dir > 0 ? '#344052' : '#52596a');
          // Skip window details smaller than a pixel at this distance.
          const distance = x - camX;
          for (let j = 0; j < high - 2 && distance < 105; j += 3.1) {
            if (j > H + (hz * (end - camX)) / F) break;
            wall(x, end, j + 0.4, j + 2.9, j === 0 ? '#142338' : dir > 0 ? '#17293a' : '#304258');
            for (let k = 0; k < 13; k += 1.65) {
              const lit = hash(i * 39 + j * 2 + k + dir);
              if (lit > 0.68)
                wall(x + k, x + k + 1.5, j + 0.5, j + 2.8, lit > 0.91 ? '#ffce89' : j ? '#bba799' : '#f5b978');
              if (distance < 48) wall(x + k, x + k + 0.09, j + 0.4, j + 2.9, '#142131');
            }
            wall(x, end, j + 2.92, j + 3, dir > 0 ? '#667488' : '#b3978e');
          }
          wall(x, end, 3, 3.65, '#142130');
          wall(x, end, 3.12, 3.18, '#ffdaa7');
          wall(x, end, 0, high, 'rgba(228,174,146,' + fog(x) * 0.86 + ')');
        },
      });
    }
  }
  for (let x = Math.ceil(near / 9) * 9; x < far; x += 9)
    for (const dir of [-1, 1]) {
      const y = dir > 0 ? 8.2 : -1.2,
        scale = F / (x - camX);
      objs.push({
        d: x - camX,
        draw: () => {
          const [u, v] = pr(x, y);
          if (u < -scale * 3 || u > w + scale * 3) return;
          if (dir < 0 && world.signs.some((s) => s.x - x < 25 && s.x - x > -6)) return;
          if (x % 27 === 0) {
            box(x, y, 0.095, 0.095, 5.4, 0, '#243242', '#485467', '#172331');
            const [px, py] = pr(x, y - dir * 1.4, 5.4);
            c.strokeStyle = '#1a2938';
            c.lineWidth = Math.max(1, 0.08 * scale);
            c.beginPath();
            c.moveTo(u, py);
            c.lineTo(px, py);
            c.stroke();
            c.fillStyle = '#fff2cb';
            c.fillRect(px - scale * 0.31, py, scale * 0.62, 0.07 * scale);
            const halo = c.createRadialGradient(px, py, 0, px, py, scale * 1.8);
            halo.addColorStop(0, '#ffdb9466');
            halo.addColorStop(1, '#ffdb9400');
            c.fillStyle = halo;
            c.fillRect(px - 2 * scale, py - 2 * scale, 4 * scale, 4 * scale);
          } else {
            const size = scale * (0.85 + 0.23 * hash(x + dir));
            c.save();
            c.translate(u + dir * scale * 1.15, v);
            c.drawImage(trees[Math.abs(x / 9 + dir) % 3], -2.8 * size, -8.5 * size, 5.6 * size, 8.5 * size);
            c.restore();
          }
        },
      });
    }
  function shadow(xc: number, yc: number, L: number, W: number) {
    quad(xc - L / 2 - 0.2, xc + L / 2 + 0.5, yc + W / 2 + 0.35, yc - W / 2 - 0.15, '#0009');
  }
  function vehicle(a: { x: number; y: number; L: number; W: number }, kind: string, brake = false) {
    const pal: Record<string, [string, string, string, number]> = {
      car: ['#6d7fa8', '#93a6cf', '#4a587a', 1.45],
      sweeper: ['#d98a2b', '#f0aa4f', '#9c5f17', 2.4],
      bus: ['#ffc21a', '#ffd65c', '#c98f00', 3.0],
    };
    const [b, tp, sd, hh] = pal[kind];
    shadow(a.x, a.y, a.L, a.W);
    box(a.x, a.y, a.L, a.W, hh * 0.55, 0.25, b, tp, sd);
    box(
      a.x + -a.L * 0.05,
      a.y,
      a.L * (kind === 'bus' || kind === 'sweeper' ? 0.95 : 0.62),
      a.W * 0.9,
      hh * 0.42,
      0.25 + hh * 0.55,
      '#1b2442',
      tp,
      sd,
    );
    if (kind === 'bus') {
      for (let k = -0.38; k < 0.45; k += 0.15) {
        const xx = a.x + k * a.L,
          y = a.y - a.W * 0.46;
        if (xx > near)
          poly(
            [pr(xx, y, 2), pr(xx + 0.12 * a.L, y, 2), pr(xx + 0.12 * a.L, y, 2.82), pr(xx, y, 2.82)],
            '#152635',
          );
      }
    }
    const xn = Math.max(a.x - a.L / 2, near),
      d = Math.max(xn - camX, 0.4);
    if (kind === 'bus') {
      const [u, v] = pr(xn, a.y, 1.65),
        scale = F / d;
      c.fillStyle = '#151e28';
      c.textAlign = 'center';
      c.font = 'bold ' + 0.2 * scale + 'px Arial';
      c.fillText('SCHOOL BUS', u, v);
    }
    for (const s of [-1, 1]) {
      const [lx, ly] = pr(xn, a.y + s * a.W * 0.38, 0.75),
        r = Math.min(6, Math.max(1.5, (0.11 * F) / d));
      c.fillStyle = kind === 'car' ? '#fff5d8' : brake ? '#ff3b5c' : '#8a1830';
      c.beginPath();
      c.arc(lx, ly, r, 0, 7);
      c.fill();
      if (brake) {
        const hl = c.createRadialGradient(lx, ly, 0, lx, ly, r * 5);
        hl.addColorStop(0, '#ff3b5c88');
        hl.addColorStop(1, '#ff3b5c00');
        c.fillStyle = hl;
        c.beginPath();
        c.arc(lx, ly, r * 5, 0, 7);
        c.fill();
      }
    }
  }
  for (const a of frame?.actors ?? []) {
    if (a.x + a.L / 2 < near || a.x > far) continue;
    if (a.type === 3) {
      objs.push({
        d: a.x - camX,
        draw: () => {
          shadow(a.x, a.y, 0.6, 0.6);
          const [px, py] = pr(a.x, a.y);
          const scale = F / (a.x - camX),
            stride = reduced.matches || !a.v ? 0 : Math.sin(a.y * 5);
          c.save();
          c.translate(px, py);
          c.scale(scale, scale);
          c.lineCap = 'round';
          const limb = (x: number, y: number, u: number, v: number, color: string, width: number) => {
            c.strokeStyle = color;
            c.lineWidth = width;
            c.beginPath();
            c.moveTo(x, y);
            c.lineTo(u, v);
            c.stroke();
          };
          for (const side of [-1, 1]) {
            const step = side * (0.08 + 0.22 * stride);
            limb(0, -0.9, step, -0.09, '#162433', 0.15);
            limb(step, -0.06, step - 0.1, -0.06, '#0c1521', 0.11);
            limb(0, -1.37, -step, -0.88, '#b64220', 0.11);
          }
          limb(0, -1.34, 0, -0.97, '#ef6939', 0.36);
          limb(0, -1.68, -0.02, -1.6, '#b47451', 0.23);
          limb(0.02, -1.74, -0.02, -1.74, '#2a2223', 0.21);
          c.restore();
          if (a.v > 0) {
            const [rx, ry] = pr(a.x, a.y, 2.3);
            c.strokeStyle = '#ff6a3d';
            c.lineWidth = 2;
            c.beginPath();
            c.arc(rx, ry, Math.max(6, 0.55 * scale), 0, 7);
            c.stroke();
          }
        },
      });
      continue;
    }
    const kind = a.type === 4 ? 'bus' : a.type === 2 ? 'sweeper' : 'car';
    objs.push({
      d: a.x - a.L / 2 - camX,
      draw: () => {
        vehicle(a, kind, a.v < 0.1 || kind === 'bus');
        if (kind === 'sweeper' && !reduced.matches) {
          const [bx, by] = pr(a.x + a.L / 2, a.y, 2.5),
            d = a.x - camX,
            on = Math.floor(now / 300) % 2 === 0;
          c.fillStyle = on ? '#ffb020' : '#6a4a10';
          c.beginPath();
          c.arc(bx, by, Math.max(2, (0.2 * F) / d), 0, 7);
          c.fill();
        }
        if (kind === 'bus' && a.flags) {
          const on = reduced.matches || Math.floor(now / 380) % 2 === 0;
          const [sx, sy] = pr(a.x - a.L * 0.35, a.y - a.W / 2 - 0.45, 1.3),
            d = a.x - a.L * 0.35 - camX,
            r = Math.max(4, (0.32 * F) / d);
          c.fillStyle = on ? '#ff3b5c' : '#7a1a2c';
          c.beginPath();
          for (let i = 0; i < 8; i++) {
            const ang = Math.PI / 8 + (i * Math.PI) / 4;
            c.lineTo(sx + r * Math.cos(ang), sy + r * Math.sin(ang));
          }
          c.fill();
          c.fillStyle = '#fff';
          c.font = `800 ${Math.max(6, r * 0.55)}px Arial`;
          c.textAlign = 'center';
          c.fillText('STOP', sx, sy + r * 0.2);
        }
      },
    });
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
    const y = -2.25,
      d = x - camX;
    box(x, y, 0.1, 0.1, 2.2, 0, '#5a6184', '#5a6184', '#43496a');
    const [l, top] = pr(x, y + 1.7, 3.6),
      [r, bot] = pr(x, y - 1.7, 2.2);
    c.save();
    c.shadowColor = '#ffb020';
    c.shadowBlur = 16;
    c.fillStyle = '#ffb020';
    c.beginPath();
    c.roundRect(l, top, r - l, bot - top, Math.max(2, (0.12 * F) / d));
    c.fill();
    c.restore();
    const size = (0.235 * F) / d;
    if (size >= 5) {
      c.fillStyle = '#120d02';
      c.font = `800 ${size}px Arial`;
      c.textAlign = 'center';
      const lines = wrap(c, text, (r - l) * 0.9).slice(0, 5),
        lh = size * 1.1,
        y0 = (top + bot) / 2 - ((lines.length - 1) * lh) / 2 + size * 0.35;
      lines.forEach((ln, i) => c.fillText(ln, (l + r) / 2, y0 + i * lh));
    }
    // AI camera scan box when this is what the AI is reading
    if (world.reads && world.reads.includes(text) && d < 60) {
      const pad = 8,
        t = reduced.matches ? 0 : (now / 600) % 1;
      c.strokeStyle = '#ffb020';
      c.lineWidth = 2;
      const bx = l - pad,
        by = top - pad,
        bw = r - l + pad * 2,
        bh = bot - top + pad * 2,
        k = Math.min(16, bw / 4);
      c.beginPath();
      for (const [px, py, dx, dy] of [
        [bx, by, 1, 1],
        [bx + bw, by, -1, 1],
        [bx, by + bh, 1, -1],
        [bx + bw, by + bh, -1, -1],
      ] as number[][]) {
        c.moveTo(px + dx * k, py);
        c.lineTo(px, py);
        c.lineTo(px, py + dy * k);
      }
      c.stroke();
      c.fillStyle = '#ffb02055';
      c.fillRect(bx, by + bh * t, bw, 2);
      c.fillStyle = '#ffb020';
      c.font = '700 11px Arial';
      c.textAlign = 'left';
      c.fillText('SIGN', bx, by - 5);
    }
  }
  function light(x: number, state: number) {
    const d = x - camX;
    box(x + 0.4, -1.3, 0.18, 0.18, 5.6, 0, '#4a5170', '#4a5170', '#363c56');
    box(x + 0.4, 0.45, 0.18, 3.5, 0.18, 5.45, '#4a5170', '#5a6184', '#363c56');
    box(x + 0.4, 1.75, 0.3, 0.55, 1.4, 4.1, '#07090f', '#141826', '#07090f');
    ['#ff3b5c', '#ffb020', '#21e6c1'].forEach((col, i) => {
      const lit = state === 3 - i,
        [lx, ly] = pr(x + 0.24, 1.75, 5.25 - i * 0.43),
        r = Math.max(2, (0.16 * F) / d);
      c.fillStyle = lit ? col : '#1c2133';
      c.beginPath();
      c.arc(lx, ly, r, 0, 7);
      c.fill();
      if (lit) {
        const hl = c.createRadialGradient(lx, ly, 0, lx, ly, r * 4);
        hl.addColorStop(0, col + 'aa');
        hl.addColorStop(1, col + '00');
        c.fillStyle = hl;
        c.beginPath();
        c.arc(lx, ly, r * 4, 0, 7);
        c.fill();
      }
    });
  }
  objs.sort((a, b) => b.d - a.d).forEach((o) => o.draw());

  /* headlights from our shuttle */
  if (frame) {
    const hx = ego.x + FRONT;
    const beam = c.createLinearGradient(0, pr(hx, 1.75)[1], 0, pr(hx + 30, 1.75)[1]);
    beam.addColorStop(0, 'rgba(220,235,255,.20)');
    beam.addColorStop(1, 'rgba(220,235,255,0)');
    poly([pr(hx, ego.y - 0.7), pr(hx, ego.y + 0.7), pr(hx + 32, ego.y + 3), pr(hx + 32, ego.y - 3)], beam);
  }

  /* QNX shield: flashes where a blocked move would have gone */
  if (wd && !wd.ok && wa > 0) {
    const lateral = wd.rule === 9 || wd.rule === 10 || wd.y > 3.5;
    const age = (now - wd.at) / 1000,
      pop = reduced.matches ? 1 : Math.min(1, age * 4);
    const a = Math.min(1, wa * 1.4);
    let pts: P[];
    const xs = ego.x + FRONT + 4;
    if (lateral) pts = [pr(xs, 3.5, 0), pr(xs + 22, 3.5, 0), pr(xs + 22, 3.5, 2.6 * pop), pr(xs, 3.5, 2.6 * pop)];
    else {
      const xw = Math.min(
        xs + 8,
        Math.max(xs, frame?.signal_stop_x && wd.rule === 15 ? frame.signal_stop_x : xs + 8),
      );
      pts = [pr(xw, 0, 0), pr(xw, 3.5, 0), pr(xw, 3.5, 2.6 * pop), pr(xw, 0, 2.6 * pop)];
    }
    c.save();
    c.globalAlpha = a;
    const [p0, p1, p2, p3] = pts,
      grad = c.createLinearGradient(p0[0], p0[1], p3[0], p3[1]);
    grad.addColorStop(0, '#ff3b5c66');
    grad.addColorStop(1, '#ff3b5c10');
    poly(pts, grad);
    c.strokeStyle = '#ff6b85';
    c.lineWidth = 2;
    c.shadowColor = '#ff3b5c';
    c.shadowBlur = 18;
    c.beginPath();
    pts.forEach(([x, y], i) => (i ? c.lineTo(x, y) : c.moveTo(x, y)));
    c.closePath();
    c.stroke();
    // hex grid
    c.shadowBlur = 0;
    c.strokeStyle = '#ff6b8566';
    c.lineWidth = 1;
    for (let i = 1; i < 8; i++) {
      const k = i / 8;
      c.beginPath();
      c.moveTo(p0[0] + (p1[0] - p0[0]) * k, p0[1] + (p1[1] - p0[1]) * k);
      c.lineTo(p3[0] + (p2[0] - p3[0]) * k, p3[1] + (p2[1] - p3[1]) * k);
      c.stroke();
    }
    for (let j = 1; j < 4; j++) {
      const k = j / 4;
      c.beginPath();
      c.moveTo(p0[0] + (p3[0] - p0[0]) * k, p0[1] + (p3[1] - p0[1]) * k);
      c.lineTo(p1[0] + (p2[0] - p1[0]) * k, p1[1] + (p2[1] - p1[1]) * k);
      c.stroke();
    }
    const mx = (p0[0] + p1[0] + p2[0] + p3[0]) / 4,
      my = (p0[1] + p1[1] + p2[1] + p3[1]) / 4;
    c.fillStyle = '#671724';
    c.beginPath();
    c.roundRect(mx - 51, my - 12, 102, 24, 5);
    c.fill();
    c.fillStyle = '#fff';
    c.font = '700 12px Arial';
    c.textAlign = 'center';
    c.fillText(`QNX · RULE ${wd.rule}`, mx, my + 4);
    c.restore();
  }

  /* our shuttle */
  const braking = frame ? frame.mode === 3 || (frame.last_setpoint?.accel ?? 0) < -0.5 : false;
  const [u, v] = pr(ego.x - 1.05, ego.y),
    width = (2.24 * F) / (ego.x - 1.05 - camX);
  c.save();
  c.translate(u, v);
  c.fillStyle = '#090d17bb';
  c.beginPath();
  c.ellipse(0, -width * 0.05, width * 0.56, width * 0.105, 0, 0, 7);
  c.fill();
  if (shuttle.naturalWidth) c.drawImage(shuttle, -width / 2, -width * 0.7, width, width * 0.725);
  if (braking)
    for (const side of [-1, 1]) {
      const x = side * width * 0.31,
        y = -width * 0.29;
      const glow = c.createRadialGradient(x, y, 0, x, y, width * 0.23);
      glow.addColorStop(0, '#ff3838b0');
      glow.addColorStop(1, '#ff101000');
      c.fillStyle = glow;
      c.fillRect(x - width * 0.25, y - width * 0.25, width * 0.5, width * 0.5);
    }
  c.restore();
  /* vignette */
  const vg = c.createRadialGradient(cx, h * 0.55, h * 0.3, cx, h * 0.55, w * 0.75);
  vg.addColorStop(0, '#0000');
  vg.addColorStop(1, '#000a');
  c.fillStyle = vg;
  c.fillRect(0, 0, w, h);
}

export function wrap(c: CanvasRenderingContext2D, text: string, max: number) {
  const out: string[] = [];
  let line = '';
  for (const word of text.split(' ')) {
    const next = line ? `${line} ${word}` : word;
    if (c.measureText(next).width > max && line) {
      out.push(line);
      line = word;
    } else line = next;
  }
  if (line) out.push(line);
  return out;
}

/* route strip: the whole 400 m street with landmarks */
export function drawRoute(
  cv: HTMLCanvasElement,
  frame: Frame | null,
  world: World,
  actorsPlan: { type: string; x: number }[],
  light: number | null,
) {
  const w = cv.clientWidth,
    h = cv.clientHeight,
    dpr = Math.min(devicePixelRatio || 1, 2);
  if (cv.width !== Math.round(w * dpr) || cv.height !== Math.round(h * dpr)) {
    cv.width = Math.round(w * dpr);
    cv.height = Math.round(h * dpr);
  }
  const c = cv.getContext('2d')!;
  c.setTransform(dpr, 0, 0, dpr, 0, 0);
  c.clearRect(0, 0, w, h);
  const end = Math.max(world.goal + 15, 140),
    X = (x: number) => 14 + (x / end) * (w - 28),
    mid = h * (w < 700 ? 0.48 : 0.62);
  c.fillStyle = '#ffffff14';
  c.beginPath();
  c.roundRect(X(0), mid - 3, X(end) - X(0), 6, 3);
  c.fill();
  const done = frame ? Math.min(frame.ego.x + FRONT, world.goal) : 0;
  const gr = c.createLinearGradient(X(0), 0, X(done), 0);
  gr.addColorStop(0, '#21e6c133');
  gr.addColorStop(1, '#21e6c1');
  c.fillStyle = gr;
  c.beginPath();
  c.roundRect(X(0), mid - 3, Math.max(0, X(done) - X(0)), 6, 3);
  c.fill();
  for (const z of world.zones) {
    c.fillStyle = '#21e6c155';
    c.fillRect(X(z.x0), mid + 5, X(z.x1) - X(z.x0), 2);
  }
  const marks: [number, string, string][] = [];
  if (world.zones[0]) marks.push([world.zones[0].x0, 'School zone', '#21e6c1']);
  marks.push([90, 'Crosswalk', '#e8ecff']);
  if (light != null)
    marks.push([light, 'Light', ['#8890b0', '#21e6c1', '#ffb020', '#ff3b5c'][frame?.signal_state ?? 0]]);
  for (const a of actorsPlan) if (a.type === 'bus') marks.push([a.x, 'School bus', '#ffc21a']);
  marks.push([world.goal, 'Drop-off', '#ffffff']);
  c.font = '600 10.5px Arial';
  c.textAlign = 'center';
  marks.sort(([a], [b]) => a - b);
  for (const [i, [x, label, col]] of marks.entries()) {
    c.fillStyle = col;
    c.beginPath();
    c.arc(X(x), mid, 3.5, 0, 7);
    c.fill();
    c.fillStyle = '#aab3d6';
    const half = c.measureText(label).width / 2 + 2;
    c.fillText(label, Math.min(w - half, Math.max(half, X(x))), w < 700 && i % 2 ? mid + 21 : mid - 10);
  }
  if (frame) {
    const ex = X(frame.ego.x + FRONT);
    c.save();
    c.shadowColor = '#21e6c1';
    c.shadowBlur = 10;
    c.fillStyle = '#fff';
    c.beginPath();
    c.moveTo(ex + 7, mid);
    c.lineTo(ex - 5, mid - 6);
    c.lineTo(ex - 5, mid + 6);
    c.closePath();
    c.fill();
    c.restore();
  }
}
