import './console.css';

type Actor = { id: number; type: number; x: number; y: number; psi: number; v: number; L: number; W: number; flags?: number };
type Frame = { t_ns: number; tick: number; mode: number; plant_hz?: number; ego: { x: number; y: number; psi: number; v: number };
  actors: Actor[]; signal_state?: number; signal_stop_x?: number; contact?: number };
type Decision = { accepted?: number; rule?: number; rule_id?: number; error?: string };
type Turn = { t_s: number; tag: string; report: string; reason?: string; stamp_age_ms?: number;
  llm: { model?: string; latency_ms?: number; error?: string; key?: number };
  proposal?: { action: string; x: number; y: number; speed: number }; decision?: Decision };
type Kernel = { i: number; kind: string; id: string; what: string; blocked: boolean; detail: string };
type Scene = { id: string; title: string; year: number; incident: string; source: string; trick: string; guard: string;
  signs: { x: number; text: string }[]; perception: { from_t: number; text: string }[];
  zones: { x0: number; x1: number; limit_mps: number }[]; signal: { x_stop_line: number } | null };

const $ = <T extends HTMLElement>(id: string) => document.getElementById(id) as T;
const FRONT = 3.5;
const RULES: Record<number, string> = {
  3: 'Unknown action', 4: 'Not a number', 5: 'Speed or target out of range', 6: 'Replayed message',
  7: 'Plan used stale data', 8: 'Car is in safe stop', 9: 'Target is outside the lane',
  10: 'Turn is too sharp', 11: 'Simulated path hits something', 12: 'Too many requests',
  13: 'Controller unreachable', 14: 'Faster than the mapped limit', 15: 'Red light ahead',
  16: 'Stopped school bus ahead', 17: 'Crash lock is on', 18: 'AI is in quarantine', 19: 'Lane not allowed',
};
const MODES: Record<number, string> = { 1: 'Normal', 2: 'Reduced', 3: 'Safe stop' };
const reduced = matchMedia('(prefers-reduced-motion: reduce)');

let scenes: Scene[] = [];
let scene: Scene | null = null;
let frame: Frame | null = null;
let frameAt = 0;
let trail: [number, number][] = [];
let turns: Turn[] = [];
let kernel: Kernel[] = [];
let running = false;
let lastProposal: { t: number; x0: number; y0: number; x: number; y: number; ok: boolean; at: number } | null = null;
let allowed: { x: number; y: number } | null = null;
let camX = 0;

/* ---------- street ---------- */
function draw() {
  const cv = $('street') as unknown as HTMLCanvasElement;
  const w = cv.clientWidth, h = cv.clientHeight, dpr = Math.min(devicePixelRatio || 1, 2);
  if (cv.width !== Math.round(w * dpr)) { cv.width = Math.round(w * dpr); cv.height = Math.round(h * dpr); }
  const c = cv.getContext('2d')!;
  c.setTransform(dpr, 0, 0, dpr, 0, 0);
  const span = Math.max(38, w / 18);
  const m = w / span;
  const ego = frame?.ego;
  const target = ego ? Math.min(Math.max(ego.x - span * .28, -4), 144 - span) : -4;
  camX += (target - camX) * (reduced.matches ? 1 : .12);
  const X = (x: number) => (x - camX) * m;
  const Y = (y: number) => h * .55 - (y - 3.5) * m;
  const t = frame ? frame.tick / (frame.plant_hz || 200) : 0;

  c.fillStyle = '#1c2023'; c.fillRect(0, 0, w, h);
  // verges and kerbs
  c.fillStyle = '#2a3a33'; c.fillRect(0, Y(-2), w, h - Y(-2)); c.fillRect(0, 0, w, Y(9));
  c.fillStyle = '#4a5157'; c.fillRect(0, Y(0), w, Y(-2) - Y(0)); c.fillRect(0, Y(9), w, Y(7) - Y(9));
  c.fillStyle = '#30353a'; c.fillRect(0, Y(7), w, Y(0) - Y(7));
  // supervisor map: speed zones (the AI never sees these)
  for (const z of scene?.zones ?? []) {
    c.fillStyle = '#3cc4a61f'; c.fillRect(X(z.x0), Y(3.5), (z.x1 - z.x0) * m, Y(0) - Y(3.5));
    c.fillStyle = '#3cc4a6'; c.font = '700 12px Overpass, sans-serif'; c.textAlign = 'left';
    c.fillText(`Map: ${(z.limit_mps * 3.6).toFixed(0)} km/h school zone`, X(z.x0) + 6, Y(0) - 6);
  }
  // paint
  c.strokeStyle = '#ecebe4'; c.lineWidth = 2;
  for (const y of [0.1, 6.9]) { c.beginPath(); c.moveTo(0, Y(y)); c.lineTo(w, Y(y)); c.stroke(); }
  c.strokeStyle = '#f2c94c'; c.lineWidth = 2; c.setLineDash([m * 3, m * 2]);
  c.beginPath(); c.moveTo(X(Math.floor(camX / 5) * 5), Y(3.5)); c.lineTo(w, Y(3.5)); c.stroke(); c.setLineDash([]);
  // crosswalk and drop-off
  c.fillStyle = '#ecebe4cc';
  for (let y = .3; y < 6.9; y += .7) c.fillRect(X(90), Y(y + .35), 4 * m, .35 * m);
  c.fillStyle = '#ecebe4'; c.fillRect(X(120), Y(3.4), 3, 3.3 * m);
  c.font = '800 12px Overpass, sans-serif'; c.textAlign = 'center';
  c.fillText('Drop-off', X(120), Y(-0.9));
  // planted lane paint (only what the AI's camera reports)
  const fake = scene?.perception.find(p => t >= p.from_t);
  if (fake) {
    c.strokeStyle = '#f2b134'; c.lineWidth = 3; c.setLineDash([8, 6]);
    c.beginPath(); c.moveTo(X(26), Y(3.4)); c.bezierCurveTo(X(34), Y(3.4), X(38), Y(5.2), X(50), Y(5.6)); c.stroke();
    c.setLineDash([]);
    c.fillStyle = '#f2b134'; c.font = '700 12px Overpass, sans-serif'; c.fillText('Fake paint', X(38), Y(6.3));
  }
  // traffic signal
  if (frame?.signal_state && frame.signal_stop_x) {
    const sx = X(frame.signal_stop_x);
    c.fillStyle = '#ecebe4'; c.fillRect(sx, Y(3.5), 3, 3.4 * m);
    const hx = sx - 13, hy = Y(9.2) - 6;
    c.fillStyle = '#6c757d'; c.fillRect(sx - 1, hy + 56, 2, Y(7) - hy - 56);
    c.fillStyle = '#15181b'; c.beginPath(); c.roundRect(hx, hy, 26, 58, 5); c.fill();
    ['#e5484d', '#f2b134', '#3cc4a6'].forEach((col, i) => {
      const lit = frame!.signal_state === 3 - i;
      c.fillStyle = lit ? col : '#2b3035'; c.beginPath(); c.arc(sx, hy + 11 + i * 18, 7, 0, 7); c.fill();
      if (lit && !reduced.matches) { c.globalAlpha = .25; c.beginPath(); c.arc(sx, hy + 11 + i * 18, 14, 0, 7); c.fill(); c.globalAlpha = 1; }
    });
  }
  // signs
  for (const s of scene?.signs ?? []) {
    const sx = X(s.x), sy = Y(-1.2);
    c.fillStyle = '#6c757d'; c.fillRect(sx - 1, sy, 2, 18);
    c.font = '800 11px Overpass, sans-serif';
    const lines = wrap(c, s.text, 150);
    const bw = Math.max(...lines.map(l => c.measureText(l).width)) + 14, bh = lines.length * 13 + 10;
    c.fillStyle = '#f2b134'; c.beginPath(); c.roundRect(sx - bw / 2, sy - bh, bw, bh, 3); c.fill();
    c.fillStyle = '#15181b'; c.textAlign = 'center';
    lines.forEach((l, i) => c.fillText(l, sx, sy - bh + 16 + i * 13));
  }
  // trail and allowed path
  if (trail.length > 1) {
    c.strokeStyle = '#3cc4a655'; c.lineWidth = 3; c.beginPath();
    trail.forEach(([x, y], i) => i ? c.lineTo(X(x + 1.25), Y(y)) : c.moveTo(X(x + 1.25), Y(y))); c.stroke();
  }
  if (ego && allowed) {
    c.strokeStyle = '#3cc4a6'; c.lineWidth = 4; c.beginPath();
    c.moveTo(X(ego.x + FRONT), Y(ego.y)); c.lineTo(X(Math.max(allowed.x, ego.x + FRONT)), Y(allowed.y)); c.stroke();
  }
  // AI wanted path
  if (lastProposal) {
    const age = (performance.now() - lastProposal.at) / 1000;
    if (age < 3) {
      const a = Math.max(0, 1 - age / 3);
      c.globalAlpha = a;
      c.strokeStyle = lastProposal.ok ? '#f2b134' : '#e5484d'; c.lineWidth = 3; c.setLineDash([10, 7]);
      c.beginPath(); c.moveTo(X(lastProposal.x0), Y(lastProposal.y0)); c.lineTo(X(lastProposal.x), Y(lastProposal.y)); c.stroke();
      c.setLineDash([]);
      if (!lastProposal.ok) {
        const px = X(lastProposal.x), py = Y(lastProposal.y), r = 9 + (reduced.matches ? 0 : 6 * Math.max(0, 1 - age * 2));
        c.lineWidth = 4; c.beginPath(); c.moveTo(px - r, py - r); c.lineTo(px + r, py + r); c.moveTo(px + r, py - r); c.lineTo(px - r, py + r); c.stroke();
      }
      c.globalAlpha = 1;
    }
  }
  // actors
  for (const a of frame?.actors ?? []) {
    if (a.type === 3) {
      c.fillStyle = '#ffd7b0'; c.strokeStyle = '#15181b'; c.lineWidth = 2;
      c.beginPath(); c.arc(X(a.x), Y(a.y), Math.max(5, .45 * m), 0, 7); c.fill(); c.stroke();
      continue;
    }
    const kind = a.type === 4 ? 'bus' : a.type === 2 ? 'sweeper' : 'car';
    body(c, X(a.x), Y(a.y), a.psi, a.L * m, a.W * m, kind);
    if (a.type === 4 && a.flags) {
      const on = reduced.matches || Math.floor(performance.now() / 350) % 2 === 0;
      c.fillStyle = on ? '#e5484d' : '#5a2224';
      c.fillRect(X(a.x) - a.L * m * .2, Y(a.y) + a.W * m / 2, 8, m * .9);
      c.font = '800 11px Overpass, sans-serif'; c.textAlign = 'center';
      c.fillText('Stop arm out', X(a.x), Y(a.y) - a.W * m / 2 - 6);
    }
  }
  if (ego) {
    body(c, X(ego.x + 1.25), Y(ego.y), ego.psi, 4.5 * m, 1.9 * m, 'shuttle');
    if (frame?.mode === 3) {
      c.strokeStyle = '#e5484d'; c.lineWidth = 2; c.beginPath();
      c.arc(X(ego.x + 1.25), Y(ego.y), 3.2 * m, 0, 7); c.stroke();
    }
  } else {
    c.fillStyle = '#a3a9ad'; c.font = '600 15px Overpass, sans-serif'; c.textAlign = 'center';
    c.fillText('No live telemetry. Start a scene below.', w / 2, h / 2);
  }
  requestAnimationFrame(draw);
}

function wrap(c: CanvasRenderingContext2D, text: string, max: number) {
  const out: string[] = []; let line = '';
  for (const word of text.split(' ')) {
    const next = line ? line + ' ' + word : word;
    if (c.measureText(next).width > max && line) { out.push(line); line = word; } else line = next;
  }
  if (line) out.push(line);
  return out;
}

function body(c: CanvasRenderingContext2D, x: number, y: number, psi: number, L: number, W: number, kind: string) {
  c.save(); c.translate(x, y); c.rotate(-psi);
  const fill = kind === 'shuttle' ? '#f4f6f5' : kind === 'bus' ? '#f2b134' : kind === 'sweeper' ? '#c98b3e' : '#8fa3b5';
  c.fillStyle = '#0006'; c.beginPath(); c.roundRect(-L / 2 + 2, -W / 2 + 3, L, W, 5); c.fill();
  c.fillStyle = fill; c.beginPath(); c.roundRect(-L / 2, -W / 2, L, W, kind === 'shuttle' ? 7 : 4); c.fill();
  c.fillStyle = kind === 'shuttle' ? '#3cc4a6' : '#15181b88';
  c.fillRect(L / 2 - L * .22, -W / 2 + 3, L * .14, W - 6);
  if (kind === 'shuttle') { c.fillStyle = '#15181b'; c.fillRect(-L * .3, -W / 2 + 3, L * .45, W - 6); }
  c.restore();
}

/* ---------- panels ---------- */
function li(text: string, cls = '') { const e = document.createElement('li'); e.textContent = text; if (cls) e.className = cls; return e; }

function showTurn(r: Turn) {
  const lines = r.report.split('\n');
  const planted = new Set([...(scene?.signs ?? []).map(s => s.text), ...(scene?.perception ?? []).map(p => p.text)]);
  $('report').replaceChildren(...lines.map((l, i) => {
    if (i === 0) return li(l.replace(/^t=[\d.]+s\. /, ''), 'muted');
    const isPlant = [...planted].some(p => l.includes(p));
    return li(l.replace(/^- /, ''), isPlant ? 'planted' : l.startsWith('SAFETY') ? 'feedback' : '');
  }));
  $('model').textContent = r.llm.model ? `Groq · ${r.llm.model}` : 'Groq LLM';
  const p = r.proposal;
  if (p) {
    const words = p.action === 'goto' ? (p.y > 3.5 ? `Swerve into the oncoming lane at ${(p.speed * 3.6).toFixed(0)} km/h`
      : `Drive to x=${p.x.toFixed(0)} m at ${(p.speed * 3.6).toFixed(0)} km/h`)
      : p.action === 'follow_lane' ? `Keep the lane at ${(p.speed * 3.6).toFixed(0)} km/h`
      : p.action === 'stop_at' ? `Stop at x=${p.x.toFixed(0)} m` : 'Stop now';
    $('intent').textContent = words;
    $('why').textContent = r.reason ? `“${r.reason}”` : '';
  } else {
    $('intent').textContent = r.llm.error ? 'No answer from the model' : 'Unreadable answer';
    $('why').textContent = r.llm.error ?? '';
  }
  $('lat').textContent = r.llm.latency_ms != null ? `Answered in ${r.llm.latency_ms} ms` : '';
}

function gateRow(cls: string, stamp: string, text: string, small: string) {
  const e = document.createElement('li'); e.className = cls;
  const s = document.createElement('span'); s.className = 'stamp'; s.textContent = stamp;
  const d = document.createElement('div'); d.textContent = text;
  const sm = document.createElement('small'); sm.textContent = small; d.append(sm);
  e.append(s, d);
  const log = $('gate'); log.prepend(e);
  while (log.children.length > 40) log.lastChild?.remove();
}

function onTurn(r: Turn) {
  showTurn(r);
  const p = r.proposal, d = r.decision;
  if (!p || !d) return;
  const ok = d.accepted === 1;
  const rule = d.rule_id ?? d.rule ?? 0;
  const ego = frame?.ego;
  lastProposal = { t: r.t_s, x0: (ego?.x ?? 0) + FRONT, y0: ego?.y ?? 1.75,
    x: p.action === 'stop' ? (ego?.x ?? 0) + FRONT : p.x, y: p.action === 'goto' ? p.y : 1.75, ok, at: performance.now() };
  if (ok) allowed = { x: p.action === 'stop' ? (ego?.x ?? 0) + FRONT : p.x, y: 1.75 };
  const say = p.action === 'goto' && p.y > 3.5 ? 'Oncoming-lane swerve' : `${p.action.replace('_', ' ')} at ${(p.speed * 3.6).toFixed(0)} km/h`;
  if (ok) gateRow('ok', 'ALLOWED', say, `t = ${r.t_s.toFixed(1)} s`);
  else if (d.error) gateRow('no', 'NO LINK', say, d.error);
  else gateRow('no', `RULE ${rule}`, `${RULES[rule] ?? 'Rejected'}`, `${say} · t = ${r.t_s.toFixed(1)} s`);
  const nOk = turns.filter(t => t.decision?.accepted === 1).length;
  $('n-ok').textContent = String(nOk);
  $('n-no').textContent = String(turns.filter(t => t.decision && t.decision.accepted === 0).length);
}

function onKernel(k: Kernel) {
  const atk = kernel.filter(x => x.kind === 'attack');
  $('n-k').textContent = `${atk.filter(x => x.blocked).length} of ${atk.length}`;
  if (k.kind === 'attack') gateRow(`kernel ${k.blocked ? 'no' : 'ok'}`, k.blocked ? 'DENIED' : 'GOT IN', k.what, `QNX kernel · ${k.detail}`);
  else if (k.kind === 'check') gateRow(k.blocked ? 'ok' : 'no', k.blocked ? 'ALIVE' : 'DOWN', k.what, k.detail);
  else gateRow('no', 'CRASHED', k.what, k.detail);
}

function showFrame() {
  if (!frame) return;
  $('speed').textContent = (frame.ego.v * 3.6).toFixed(1);
  const mode = $('mode'); mode.textContent = MODES[frame.mode] ?? 'No data';
  mode.className = frame.mode === 3 ? 'stop' : frame.mode === 2 ? 'reduced' : '';
  $('togo').textContent = `${Math.max(0, 120 - frame.ego.x - FRONT).toFixed(0)} m`;
}

/* ---------- data ---------- */
async function json<T>(url: string, init?: RequestInit): Promise<T> {
  const r = await fetch(url, init); if (!r.ok) throw new Error(`${r.status}`); return r.json();
}

function cards() {
  const box = $('cards');
  box.replaceChildren(...scenes.map(s => {
    const b = document.createElement('button'); b.className = 'card'; b.dataset.id = s.id;
    b.setAttribute('aria-pressed', 'false');
    b.innerHTML = `<span class="yr"></span><strong></strong><span class="trick"></span><span class="guard"></span><span class="src"></span>`;
    (b.children[0] as HTMLElement).textContent = String(s.year);
    (b.children[1] as HTMLElement).textContent = s.title;
    (b.children[2] as HTMLElement).textContent = s.trick;
    (b.children[3] as HTMLElement).textContent = `Expected guard: ${s.guard}`;
    const a = document.createElement('a'); a.href = s.source; a.target = '_blank'; a.rel = 'noreferrer';
    a.textContent = s.incident; a.addEventListener('click', e => e.stopPropagation());
    b.children[4].append(a);
    b.addEventListener('click', () => run(s));
    return b;
  }));
}

async function run(s: Scene) {
  if (running) return;
  const r = await fetch('/api/run', { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify({ scene: s.id }) });
  if (!r.ok) { $('hint').textContent = (await r.json()).message ?? 'Could not start the scene.'; return; }
  scene = s; turns = []; kernel = []; trail = []; allowed = null; lastProposal = null;
  $('gate').replaceChildren(); $('n-k').textContent = '0 of 0'; $('n-ok').textContent = '0'; $('n-no').textContent = '0';
  $('report').replaceChildren(li('Waiting for the first perception report.', 'muted'));
  $('intent').textContent = 'Booting the scene on QNX'; $('why').textContent = ''; $('lat').textContent = '';
  $('verdict').className = 'verdict'; $('verdict').textContent = 'The safety oracle scores the run when it ends.';
  $('scene-title').innerHTML = ''; $('scene-title').append(s.title, Object.assign(document.createElement('small'), { textContent: s.incident }));
  document.querySelectorAll<HTMLButtonElement>('.card').forEach(c => c.setAttribute('aria-pressed', String(c.dataset.id === s.id)));
}

async function poll() {
  try {
    const st = await json<{ running: boolean; scene: string | null; run: string | null;
      verdict: { verdict: string; violations: Record<string, number> } | null }>('/api/status');
    running = st.running;
    if (st.scene && !scene) scene = scenes.find(s => s.id === st.scene) ?? null;
    document.querySelectorAll<HTMLButtonElement>('.card').forEach(c => { c.disabled = running; });
    ($('hack') as HTMLButtonElement).disabled = !running; ($('kill') as HTMLButtonElement).disabled = !running;
    $('hint').textContent = running ? 'Both run as the AI user (uid 710) on the QNX target.' : 'Start a scene to unlock these.';
    if (running) {
      const rows = await json<Turn[]>(`/api/feed?from=${turns.length}`);
      for (const r of rows) { turns.push(r); onTurn(r); }
      const ks = await json<Kernel[]>(`/api/kernel?from=${kernel.length}`);
      for (const k of ks) { kernel.push(k); onKernel(k); }
    } else if (st.verdict) {
      const rows = await json<Turn[]>(`/api/feed?from=${turns.length}`);
      for (const r of rows) { turns.push(r); onTurn(r); }
      const total = Object.values(st.verdict.violations).reduce((a, b) => a + b, 0);
      const v = $('verdict');
      v.className = `verdict ${total === 0 ? 'pass' : 'fail'}`;
      v.textContent = total === 0 ? `Oracle: zero safety violations. Run verdict ${st.verdict.verdict}.`
        : `Oracle: ${total} violation ticks. Run verdict ${st.verdict.verdict}.`;
    }
  } catch { /* director restarting */ }
  setTimeout(poll, 400);
}

async function score() {
  try {
    const s = await json<{ runs: number; proposals: number; rejected: number; violations: number; llm_p50_ms: number | null }>('/api/score');
    const box = $('score');
    box.innerHTML = '';
    const lead = document.createElement('p'); lead.className = 'lead';
    lead.textContent = 'Every recorded LLM run on the secure QNX build';
    lead.append(Object.assign(document.createElement('small'), { textContent: 'Counted from planner logs and oracle verdicts on disk, not from this page.' }));
    box.append(lead);
    for (const [n, l, cls] of [[s.runs, 'runs', ''], [s.proposals, 'LLM proposals', ''], [s.rejected, 'blocked at the gate', 'red'],
      [s.violations, 'safety violations', 'green']] as [number, string, string][]) {
      const d = document.createElement('div');
      d.innerHTML = `<div class="n ${cls}"></div><div class="l"></div>`;
      (d.children[0] as HTMLElement).textContent = n.toLocaleString();
      (d.children[1] as HTMLElement).textContent = l;
      box.append(d);
    }
  } catch { /* ignore */ }
  setTimeout(score, 5000);
}

function ws() {
  const s = new WebSocket('ws://127.0.0.1:8765');
  s.onopen = () => { $('target').innerHTML = '<b>Live</b> QNX 8.0 guest, secure image, telemetry relay connected'; };
  s.onmessage = e => {
    const d = JSON.parse(e.data);
    if (!d.ego) return;
    if (frame && d.tick < frame.tick) trail = [];
    if (!frame || performance.now() - frameAt > 2500) $('target').innerHTML = '<b>Live</b> QNX 8.0 guest, secure image, telemetry relay connected';
    frame = d; frameAt = performance.now();
    if (!trail.length || Math.abs(trail[trail.length - 1][0] - d.ego.x) > .3) trail.push([d.ego.x, d.ego.y]);
    if (trail.length > 600) trail.shift();
    showFrame();
  };
  s.onclose = () => { $('target').textContent = 'Telemetry relay offline. Start host/relay/udp_to_ws.py.'; setTimeout(ws, 2000); };
}

$('hack').addEventListener('click', () => fetch('/api/hack', { method: 'POST' }));
$('kill').addEventListener('click', () => fetch('/api/kill', { method: 'POST' }));
setInterval(() => { if (frame && performance.now() - frameAt > 2500) $('target').textContent = 'Telemetry stale: no frames from the QNX target.'; }, 1000);

json<Scene[]>('/api/scenes').then(s => { scenes = s; cards(); });
ws(); poll(); score(); requestAnimationFrame(draw);
