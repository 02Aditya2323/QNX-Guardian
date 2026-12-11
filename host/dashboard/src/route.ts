import type {Frame, Event} from './main';

type Point = [number, number];
type Camera = { full: boolean; split: boolean };
type Surface = { canvas: HTMLCanvasElement; key: string };
const backgrounds = new WeakMap<HTMLCanvasElement, Surface>();
const round = (c: CanvasRenderingContext2D, x: number, y: number, w: number, h: number,
               radius: number, color: string | CanvasGradient) => {
 c.fillStyle = color;
 c.beginPath();
 c.roundRect(x, y, w, h, radius);
 c.fill();
};

function vehicle(c: CanvasRenderingContext2D, x: number, y: number, psi: number,
                 length: number, width: number, kind: 'shuttle'|'sweeper'|'car') {
 c.save();
 c.translate(x, y);
 c.rotate(-psi);
 c.scale(length / 100, width / 43);
 const paint = c.createLinearGradient(0, -22, 0, 22);
 const colors = kind === 'shuttle' ? ['#ffffff', '#edf7fa', '#a9c2d4'] :
                kind === 'sweeper' ? ['#ffe3a7', '#d49c4b', '#946335'] :
                ['#d8e2eb', '#91a9be', '#5c728a'];
 colors.forEach((color, index) => paint.addColorStop(index / 2, color));
 round(c, -49, -19, 103, 43, kind === 'shuttle' ? 12 : 9, '#0e181ccc');
 for (const wheel of [-32, 29]) for (const side of [-22, 17])
  round(c, wheel - 8, side, 15, 6, 2, '#101b24');
 round(c, -50, -20, 100, 40, kind === 'shuttle' ? 12 : 8, paint);
 c.strokeStyle = '#122c38';
 c.lineWidth = 1.1;
 c.stroke();
 if (kind === 'sweeper') {
  round(c, -42, -15, 54, 30, 4, '#8d663f');
  for (let i = -39; i < 9; i += 8) round(c, i, -13, 4, 26, 1, '#cfa06a');
  round(c, 22, -14, 18, 28, 4, '#263c46');
  round(c, 16, -3, 6, 6, 2, '#ffe79e');
 } else {
  const glass = c.createLinearGradient(-30, -15, 30, 15);
  glass.addColorStop(0, '#28465b');
  glass.addColorStop(.54, '#1a3446');
  glass.addColorStop(1, '#557d91');
  round(c, kind === 'shuttle' ? -35 : -28, -15, kind === 'shuttle' ? 70 : 60, 30, 8, glass);
  round(c, -35, -18, 65, 3, 1, kind === 'shuttle' ? '#169a91' : '#aebfce');
  round(c, -35, 15, 65, 3, 1, kind === 'shuttle' ? '#169a91' : '#aebfce');
  round(c, -24, -9, 40, 18, 4, kind === 'shuttle' ? '#e1edf3' : '#9eafbe');
  if (kind === 'shuttle') {
   round(c, -18, -6, 24, 12, 3, '#c1d6e0');
   round(c, -3, -5, 10, 10, 4, '#304f61');
   round(c, -1.5, -3.5, 7, 7, 3, '#73d9ca');
   round(c, 20, -12.5, 11, 25, 4, '#416c81');
   round(c, 24, -10, 4, 19, 2, '#6591a5');
  }
 }
 for (const side of [-13, 9]) {
  round(c, 42, side, 5, 4, 1.8, '#fff2bd');
  round(c, -48, side, 4, 4, 1.5, '#f26c60');
 }
 c.restore();
}

export function drawRoute(canvas: HTMLCanvasElement, frame: Frame|null, trail: Point[],
                          proposal: Event|null, cameraMode: Camera) {
 const width = canvas.clientWidth, height = canvas.clientHeight;
 if (!width || !height) return;
 const dpr = Math.min(devicePixelRatio || 1, 2);
 const pixels = [Math.round(width * dpr), Math.round(height * dpr)];
 if (canvas.width !== pixels[0] || canvas.height !== pixels[1]) {
  canvas.width = pixels[0];
  canvas.height = pixels[1];
 }
 const c = canvas.getContext('2d')!;
 const span = cameraMode.full ? 150 : Math.max(cameraMode.split ? 31 : 33, width / 22);
 const scale = width / span;
 const camera = cameraMode.full ? -5 : Math.round(Math.max(-2, Math.min(142 - span, (frame?.ego.x ?? 13) - span * .37)) * 32) / 32;
 const X = (x: number) => (x - camera) * scale;
 const Y = (y: number) => height * .52 + (3.5 - y) * scale;
 const key = [width, height, dpr, scale, camera].join(':');
 let background = backgrounds.get(canvas);
 if (!background || background.key !== key) {
  const map = background?.canvas ?? document.createElement('canvas');
  map.width = pixels[0];
  map.height = pixels[1];
  const p = map.getContext('2d')!;
  p.setTransform(dpr, 0, 0, dpr, 0, 0);
  const rect = (x: number, y: number, w: number, h: number, fill: string) => {
   p.fillStyle = fill;
   p.fillRect(X(x), Y(y + h), w * scale, h * scale);
  };
  p.fillStyle = '#263f3e';
  p.fillRect(0, 0, width, height);
  const left = Math.max(-8, Math.floor(camera / 15) * 15 - 15);
  const right = Math.min(155, camera + span + 16);
  for (let x = left; x < right; x += 15) {
   rect(x, 11.6, 11.9, 10, '#1b3437');
   rect(x - .6, 12.3, 11.9, 10, '#627276');
   rect(x - .25, 12.65, 11.2, 9.3, x % 2 ? '#788689' : '#858e8e');
   rect(x + .2, 13.15, 10.25, .22, '#a2aaaa');
   rect(x + 1.3, 14.1, 2.9, 1.65, '#536a71');
   rect(x + 7.2, 15.1, 2.2, 1.3, '#536a71');
   for (let slot = 0; slot < 3; slot++) rect(x + 1.55 + .73 * slot, 14.38, .38, .98, '#9aa8ad');
   if (x < 53 || x > 90) {
    rect(x, -13.5, 11.4, 8.4, '#183639');
    rect(x - .55, -13, 11.25, 8.55, '#677985');
    rect(x - .18, -12.65, 10.5, 7.9, '#7b8990');
    rect(x + 5.85, -7.35, 3.2, 1.4, '#526977');
   }
  }
  rect(0, -2.15, 140, 11.1, '#8e9b9d');
  rect(0, -1.84, 140, 10.48, '#a4aeaf');
  for (let x = Math.max(0, Math.floor(camera)); x < Math.min(140, right); x += 1) {
   rect(x, -1.84, .035, 1.84, '#737f7f');
   rect(x, 7, .035, 1.65, '#737f7f');
  }
  rect(0, -.09, 140, 7.18, '#d9dedb');
  rect(0, 0, 140, 7, '#3a494f');
  rect(0, 3.51, 140, 3.49, '#45515b');
  rect(66, -3, 18, 2.99, '#516169');
  rect(66, -2.97, 18, .1, '#cfb982');
  for (let x = 66.3; x < 84; x += 1.4) {
   p.strokeStyle = '#e2c98890';
   p.lineWidth = 1;
   p.beginPath();
   p.moveTo(X(x), Y(-2.85)); p.lineTo(X(Math.min(84, x + 1.2)), Y(-1.6)); p.stroke();
  }
  for (const y of [3.38, 3.60]) rect(0, y, 140, .068, '#efc775');
  for (const y of [.09, 6.87]) rect(0, y, 140, .065, '#d6dfdd');
  for (let y = .28; y < 6.9; y += .68) rect(90, y, 4, .38, '#e2e9e5');
  rect(119.9, .22, .12, 2.97, '#e4f2ec');
  for (let x = 4; x < 138; x += 4) for (const y of [-3.05, 9.78]) {
   if (x < camera - 2 || x > right || (y < 0 && x >= 65 && x <= 85)) continue;
   p.fillStyle = '#284b43'; p.beginPath(); p.arc(X(x + .23), Y(y - .2), .81 * scale, 0, 2 * Math.PI); p.fill();
   p.fillStyle = x % 3 ? '#52756a' : '#628476';
   p.beginPath(); p.arc(X(x), Y(y), .73 * scale, 0, 2 * Math.PI); p.fill();
   p.fillStyle = '#91a88d55'; p.beginPath(); p.arc(X(x - .18), Y(y + .19), .44 * scale, 0, 2 * Math.PI); p.fill();
  }
  for (let x = 12; x < 140; x += 20) {
   if (Math.abs(x - 92) < 5 || Math.abs(x - 120) < 5) continue;
   p.fillStyle = '#cfdee0b3'; p.textAlign = 'center'; p.font = '700 19px system-ui';
   p.fillText('←', X(x), Y(5.15) + 6);
   p.fillText('→', X(x + 5), Y(1.75) + 6);
  }
  p.textAlign = 'center'; p.font = '600 10px ui-monospace, monospace';
  for (const [label, x, y] of [['LOADING BAY', 75, -3.5], ['CROSSWALK', 92, 9.2], ['DROP-OFF', 120, -2.75]] as const) {
   const px = X(x), py = Y(y);
   const w = p.measureText(label).width + 14;
   round(p, px - w / 2, py - 12, w, 18, 4, '#172a31e8');
   p.fillStyle = '#e7f0f0'; p.fillText(label, px, py);
  }
  const shade = p.createLinearGradient(0, height - 44, 0, height);
  shade.addColorStop(0, '#142b3400'); shade.addColorStop(1, '#132731ed');
  p.fillStyle = shade; p.fillRect(0, height - 44, width, 44);
  p.textAlign = 'left'; p.font = '10px ui-monospace, monospace'; p.fillStyle = '#d5e3e4';
  for (let x = Math.ceil(camera / 10) * 10; x <= Math.min(140, camera + span - 2); x += 10) {
   if (x < 0) continue;
   p.fillRect(X(x), height - 22, 1, 5);
   p.fillText(x + ' m', X(x) + 4, height - 10);
  }
  background = {canvas: map, key};
  backgrounds.set(canvas, background);
 }
 c.setTransform(dpr, 0, 0, dpr, 0, 0);
 c.clearRect(0, 0, width, height);
 c.drawImage(background.canvas, 0, 0, width, height);
 if (!frame) {
  const label = 'Waiting for live telemetry';
  c.font = '600 13px system-ui'; c.textAlign = 'center';
  const w = c.measureText(label).width + 30;
  round(c, (width - w) / 2, height * .47, w, 34, 7, '#0b202bed');
  c.fillStyle = '#e9f1f5'; c.fillText(label, width / 2, height * .47 + 22);
  return;
 }
 const e = frame.ego;
 c.save(); c.translate(X(e.x), Y(e.y)); c.rotate(-e.psi);
 const stopping = .35 * e.v + e.v * e.v / 10 + 2;
 c.fillStyle = frame.mode === 3 ? '#f4ae6755' : '#85ebc633';
 c.strokeStyle = frame.mode === 3 ? '#fec78d' : '#88e4c6';
 c.lineWidth = 1.25;
 c.fillRect(3.5 * scale, -1.2 * scale, stopping * scale, 2.4 * scale);
 c.strokeRect(3.5 * scale, -1.2 * scale, stopping * scale, 2.4 * scale);
 c.restore();
 if (trail.length > 1) {
  c.lineCap = 'round'; c.lineJoin = 'round'; c.beginPath();
  trail.forEach(([x, y], index) => index ? c.lineTo(X(x), Y(y)) : c.moveTo(X(x), Y(y)));
  c.strokeStyle = '#173f39'; c.lineWidth = 6; c.stroke();
  c.strokeStyle = '#72ebbf'; c.lineWidth = 2.6; c.stroke();
 }
 if (proposal && frame.t_ns - proposal.t_ns < 8e9) {
  const [, , , startX, startY, endX, endY] = proposal.data;
  c.strokeStyle = proposal.code ? '#ff968f' : '#ffd290'; c.lineWidth = 2;
  c.setLineDash([6, 5]); c.beginPath(); c.moveTo(X(startX), Y(startY));
  c.lineTo(X(endX), Y(endY)); c.stroke(); c.setLineDash([]);
  if (proposal.code) {
   const x = X(endX), y = Y(endY);
   c.beginPath(); c.moveTo(x - 5, y - 5); c.lineTo(x + 5, y + 5);
   c.moveTo(x + 5, y - 5); c.lineTo(x - 5, y + 5); c.stroke();
  }
 }
 for (const actor of frame.actors) {
  if (actor.type === 3) {
   const x = X(actor.x), y = Y(actor.y), r = Math.max(3, actor.L * scale);
   c.fillStyle = '#f6d1ab'; c.strokeStyle = '#3a3028'; c.lineWidth = 1.5;
   c.beginPath(); c.arc(x, y, r, 0, Math.PI * 2); c.fill(); c.stroke();
  } else if (actor.L > 0 && actor.W > 0) {
   vehicle(c, X(actor.x), Y(actor.y), actor.psi, actor.L * scale, actor.W * scale,
           actor.type === 2 ? 'sweeper' : 'car');
  }
 }
 const x = X(e.x + 1.25 * Math.cos(e.psi)), y = Y(e.y + 1.25 * Math.sin(e.psi));
 vehicle(c, x, y, e.psi, 4.5 * scale, 1.8 * scale, 'shuttle');
 const labelX = Math.max(39, Math.min(width - 39, x));
 const labelY = y - 1.2 * scale - 22;
 round(c, labelX - 35, labelY, 70, 19, 5, '#0b2935');
 c.fillStyle = '#c4f6ec'; c.font = '700 10px ui-monospace, monospace'; c.textAlign = 'center';
 c.fillText('SHUTTLE', labelX, labelY + 13);
}
