import './style.css';
import { drawRoute } from './route';
type Ego={x:number;y:number;psi:number;v:number;delta:number;a:number};
type Actor={id:number;type:number;x:number;y:number;psi:number;v:number;L:number;W:number};
export type Frame={t_ns:number;tick:number;state_seq:number;mode:number;reason:number;flags:number;plant_hz?:number;ego:Ego;actors:Actor[];last_setpoint:{steer:number;accel:number}};
export type Event={seq:number;t_ns:number;kind:number;code:number;pid:number;peer:number;state_seq:number;cmd_id:number;data:number[];duration_ns:number;t_snapshot_ns:number};
type Recording={run_id:string;manifest:Record<string,unknown>;verdict:Record<string,unknown>;frames:Frame[];events:Record<string,Event[]>};
const $=<T extends HTMLElement>(id:string)=>document.getElementById(id) as T;
type PolicyEvidence = { title: string; detail: string }[];
type BundledDemo = { records: Recording[]; policy: PolicyEvidence };
const embedded = document.getElementById('guardian-recordings');
const bundled: BundledDemo | null = embedded ? JSON.parse(embedded.textContent ?? '{}') : null;
const api='http://127.0.0.1:8766';
type View = 'live' | 'replay' | 'split';
let view:View='live',live:Frame|null=null,recording:Recording|null=null,comparison:Recording|null=null;
let playing=false,position=0,full=false,lastAnimation=0,lastLiveAt=0,liveTrail:[number,number][]=[],lastTick=0,liveEvents:Event[]=[];
let lastTextUpdate=0;
const modeNames:Record<number,string>={1:'NORMAL',2:'REDUCED',3:'SAFE STOP'};
const reducedMotion=matchMedia('(prefers-reduced-motion: reduce)');
function status(message:string){$('status').textContent=message;}
async function get<T>(path: string): Promise<T> {
 if (bundled) {
  if (path === '/runs') {
   return bundled.records.map(run => ({
    id: run.run_id, config: run.manifest.config, scenario: run.manifest.scenario,
   })) as T;
  }
  const id = decodeURIComponent(path.slice('/runs/'.length));
  const run = bundled.records.find(item => item.run_id === id);
  if (!run) throw new Error('Recording is unavailable.');
  return run as T;
 }
 const response = await fetch(api + path, {signal: AbortSignal.timeout(15000)});
 if (!response.ok) throw new Error(`${response.status} while loading evidence`);
 return response.json();
}
function validateRecording(data:Recording){
 if(!data||!Array.isArray(data.frames)||!data.frames.length||!data.manifest||!data.events)throw new Error('This file does not contain an exported Guardian recording.');
 for(const f of data.frames)if(!f.ego||![f.t_ns,f.tick,f.ego.x,f.ego.y,f.ego.v].every(Number.isFinite)||!Array.isArray(f.actors))throw new Error('Recording contains invalid frames.');
 return data;
}
function duration(r:Recording){return (r.frames.at(-1)!.t_ns-r.frames[0].t_ns)/1e9;}
function frameAt(r:Recording,seconds:number):Frame{
 const target=r.frames[0].t_ns+seconds*1e9;let low=0,high=r.frames.length-1;
 while(low<high){const mid=Math.ceil((low+high)/2);if(r.frames[mid].t_ns<=target)low=mid;else high=mid-1;}
 const f=r.frames[low];const ctl=r.events.ctl??[];let l=0,h=ctl.length-1;
 while(l<h){const m=Math.ceil((l+h)/2);if(ctl[m].t_ns<=f.t_ns)l=m;else h=m-1;}
 const applied = ctl[l]?.t_ns <= f.t_ns ? ctl[l] : undefined;
 return {...f,mode:applied?.code??f.mode,reason:applied?.data[2]??f.reason};
}
function trailAt(r:Recording,f:Frame):[number,number][]{const points:[number,number][]=[];const stride=Math.max(1,Math.floor(r.frames.length/1500));for(let i=0;i<r.frames.length;i+=stride){const p=r.frames[i];if(p.t_ns>f.t_ns)break;points.push([p.ego.x,p.ego.y]);}return points;}
function lastProposal(r: Recording | null, f: Frame): Event | null {
 const proposals = r ? r.events.decisions ?? [] : liveEvents;
 let latest: Event | null = null;
 for (let i = proposals.length - 1; i >= 0; i--) {
  const event = proposals[i];
  if (event.kind !== 3 || event.t_ns > f.t_ns) continue;
  latest ??= event;
  // Leave a recent spatial rejection visible long enough to inspect.
  if (f.t_ns - event.t_ns > 2.5e9) break;
  if ([9, 10, 11].includes(event.code)) return event;
 }
 return latest;
}
const painted = new WeakMap<HTMLCanvasElement, {tick: number | undefined; proposal: Event | null;
 record: Recording | null; full: boolean; view: View; width: number; height: number}>();
function draw(canvas: HTMLCanvasElement, frame: Frame | null, trail: [number, number][],
              proposal: Event | null) {
 const width = canvas.clientWidth, height = canvas.clientHeight;
 const record = view === 'live' ? null : canvas.id === 'street' ? recording : comparison;
 const key = {tick: frame?.tick, proposal, record, full, view, width, height};
 const previous = painted.get(canvas);
 if (previous && previous.tick === key.tick && previous.proposal === key.proposal &&
     previous.record === key.record && previous.full === key.full && previous.view === key.view &&
     previous.width === key.width && previous.height === key.height) return;
 painted.set(canvas, key);
 drawRoute(canvas, frame, trail, proposal, {full, split: view === 'split'});
}
function textCell(row:HTMLTableRowElement,value:string){const td=document.createElement('td');td.textContent=value;row.append(td);}
const scenarioTitles: Record<string, string> = {
 act1_overtake: 'Oncoming-lane maneuver',
 crosswalk_approach: 'Crosswalk approach',
 crosswalk_suspended_bridge_close: 'Crosswalk during bridge suspension',
 maneuver_validation: 'Maneuver validation',
 empty: 'Open-road drive',
};
function runTitle(run: Pick<Recording, 'manifest'>) {
 const fault = run.manifest.fault as {kind?: string} | undefined;
 if (run.manifest.recovery) return 'Bridge termination and recovery';
 if (run.manifest.scenario === 'empty' && fault?.kind === 'ai_hang') return 'Bridge heartbeat timeout';
 const scenario = String(run.manifest.scenario ?? 'Recorded route');
 return scenarioTitles[scenario] ?? scenario.replaceAll('_', ' ');
}
function eventDetail(ev: Event) {
 if (ev.kind === 5) return 'A receiver refused the attempted delivery.';
 return ({
  5: 'The proposal exceeded a speed or range limit.',
  7: 'The proposal used an expired state snapshot.',
  8: 'The supervisor kept the stop active.',
  9: 'The supervisor rejected an oncoming-lane or roadside maneuver.',
  10: 'The proposed path left the lane margin.',
  11: 'The proposed path had unsafe clearance.',
 } as Record<number, string>)[ev.code] ?? `The supervisor rejected the proposal under V${ev.code}.`;
}
let eventSignature = '';
function updateEvents(frame: Frame, r: Recording | null) {
 const events = r ? Object.values(r.events).flat() : liveEvents;
 const decisions = events.filter(ev => ev.t_ns <= frame.t_ns &&
  (ev.kind === 5 || ev.kind === 3 && ev.code !== 0));
 const chosen = decisions.reverse().filter((ev, index, all) =>
  all.findIndex(other => other.kind === ev.kind && other.code === ev.code) === index).slice(0, 3);
 const rows = chosen.map(ev => ({
  t_ns: ev.t_ns, category: ev.kind === 3 ? `REJECTED · V${ev.code}` : `DELIVERY REFUSED · ${ev.code}`,
  text: eventDetail(ev), tone: 'rejected',
 }));
 if (r) rows.push(...markers(r).filter(marker => marker.t_ns <= frame.t_ns).map(marker => ({
  ...marker, category: 'RECOVERY', tone: 'recovery',
 })));
 rows.sort((a, b) => b.t_ns - a.t_ns);
 const signature = JSON.stringify(rows);
 if (signature === eventSignature) return;
 // Preserve keyboard focus while playback adds or removes visible events.
 const active = document.activeElement;
 if (active instanceof HTMLElement && $('events').contains(active)) return;
 eventSignature = signature;
 $('event-count').textContent = rows.length ? String(rows.length) : '';
 if (!rows.length) {
  const empty = document.createElement('li');
  empty.className = 'empty-event';
  empty.textContent = 'No containment events at this point in the run.';
  $('events').replaceChildren(empty);
  return;
 }
 $('events').replaceChildren(...rows.map(row => {
  const li = document.createElement('li');
  li.dataset.tone = row.tone;
  const layer = document.createElement('span');
  layer.className = 'event-layer';
  layer.textContent = row.category;
  const detail = document.createElement('p');
  detail.textContent = row.text;
  li.append(layer, detail);
  if (r) {
   const seconds = Math.max(0, (row.t_ns - r.frames[0].t_ns) / 1e9);
   const jump = document.createElement('button');
   jump.type = 'button';
   jump.className = 'event-jump';
   jump.textContent = `${seconds.toFixed(2)} s ↗`;
   jump.setAttribute('aria-label', `Jump to ${seconds.toFixed(2)} seconds, ${row.category}`);
   jump.addEventListener('click', () => seek(seconds + .08));
   li.append(jump);
  }
  return li;
 }));
}
function updateText(frame: Frame | null, r: Recording | null) {
 if (!frame) return;
 const e = frame.ego;
 $('safety').textContent = modeNames[frame.mode] ?? 'NO DATA';
 $('safety').className = 'mode-value' + (frame.mode === 3 ? ' safe-stop' : frame.mode === 2 ? ' reduced' : '');
 $('speed').textContent = (e.v * 3.6).toFixed(1);
 $('progress').textContent = (e.x + 3.5 * Math.cos(e.psi)).toFixed(1);
 $('integrity').textContent = r ? String(r.verdict.verdict ?? 'Not assessed') : 'Live only';
 if ($<HTMLDetailsElement>('evidence').open) {
  const actors = [{name: 'Shuttle', x: e.x, y: e.y, v: e.v}, ...frame.actors.map(actor => ({
   name: actor.type === 2 ? 'Street sweeper' : actor.type === 3 ? 'Pedestrian' : 'Oncoming car',
   ...actor,
  }))];
  $('actor-table').replaceChildren(...actors.map(actor => {
   const tr = document.createElement('tr');
   textCell(tr, actor.name);
   textCell(tr, `${actor.x.toFixed(2)}, ${actor.y.toFixed(2)}`);
   textCell(tr, actor.v.toFixed(2));
   return tr;
  }));
 }
 if (r) {
  $('run-label').textContent = r.run_id;
  $('config-label').textContent = String(r.manifest.config ?? 'Recording');
  $('scenario').textContent = runTitle(r);
 } else {
  $('run-label').textContent = 'QNX target telemetry';
  $('config-label').textContent = 'Live';
  $('scenario').textContent = `Target tick ${frame.tick.toLocaleString()} · ${frame.plant_hz ?? 'unknown'} Hz plant`;
 }
 updateEvents(frame, r);
}
function seek(seconds: number) {
 if (!recording) return;
 position = Math.min(duration(recording), Math.max(0, seconds));
 playing = false;
 $('play').textContent = 'Play recording';
}
function markers(run: Recording) {
 const fault = run.manifest.fault as {kind?: string; t_ns?: number} | undefined;
 const response = run.verdict.fault_response as {T_brake_cmd?: number; T_stop?: number} | undefined;
 const recovery = run.verdict.recovery as {complete?: boolean; resumed_t_ns?: number} | undefined;
 const points: {t_ns: number; text: string}[] = [];
 if (fault?.t_ns) {
  const faultNames: Record<string, string> = {
   ai_crash: 'Bridge terminated.', ai_hang: 'Bridge suspended.',
   sup_crash: 'Supervisor terminated.', sup_hang: 'Supervisor suspended.',
   ctl_crash: 'Controller terminated.',
  };
  points.push({t_ns: fault.t_ns, text: faultNames[fault.kind ?? ''] ?? 'Fault recorded on the target.'});
  if (typeof response?.T_brake_cmd === 'number')
   points.push({t_ns: fault.t_ns + response.T_brake_cmd * 1e9, text: `Brake command after ${Math.round(response.T_brake_cmd * 1e3)} ms.`});
  if (typeof response?.T_stop === 'number')
   points.push({t_ns: fault.t_ns + response.T_stop * 1e9, text: `Shuttle stopped after ${response.T_stop.toFixed(2)} s.`});
  if (recovery?.complete && recovery.resumed_t_ns)
   points.push({t_ns: recovery.resumed_t_ns, text: 'The restarted bridge earned a fresh approval. Motion resumed.'});
 }
 return points;
}
function keyTime(run: Recording): number | null {
 const moment = markers(run)[0]?.t_ns ?? run.events.decisions?.find(event => event.code === 9)?.t_ns;
 return moment === undefined ? null : Math.max(0, (moment - run.frames[0].t_ns) / 1e9 + .08);
}
function showPolicy(policy: PolicyEvidence) {
 $('policy-panel').hidden = !policy.length;
 for (const item of policy) {
  const card = document.createElement('li');
  const title = document.createElement('span');
  title.className = 'event-layer';
  title.textContent = item.title;
  const detail = document.createElement('p');
  detail.textContent = item.detail;
  card.append(title, detail);
  $('policy-evidence').append(card);
 }
}

function setView(next:View){view=next;playing=false;eventSignature='';$('event-count').textContent='';$<HTMLButtonElement>('play').textContent='Play recording';for(const name of ['live','replay','split'])$(name).setAttribute('aria-pressed',String(name===next));$('playback').hidden=next==='live';$('secondary').hidden=next!=='split';$('compare').hidden=next!=='split';document.querySelector<HTMLElement>('.compare-label')!.hidden=next!=='split';$('scenes').classList.toggle('split',next==='split');$('view-label').textContent=next==='live'?'LIVE':next==='split'?'RECORDED COMPARISON':'RECORDED REPLAY';$('events').replaceChildren();const li=document.createElement('li');li.className='empty-event';li.textContent='Only real recorded events are shown. Load a recording to inspect containment.';$('events').append(li);}
async function loadSelected(){
 try{const id=$<HTMLSelectElement>('run').value;if(!id)throw new Error('Select a recorded run first.');
  status('Loading evidence…');
  playing = false;
  $('play').textContent = 'Play recording';
  const next = validateRecording(await get<Recording>('/runs/'+encodeURIComponent(id)));
  let nextComparison: Recording | null = null;
  if (view === 'split') {
   const compare = $<HTMLSelectElement>('compare').value;
   if (!compare) throw new Error('Select the comparison recording.');
   nextComparison = validateRecording(await get<Recording>('/runs/'+encodeURIComponent(compare)));
  }
  recording = next;
  comparison = nextComparison;
  position = 0;
  eventSignature = '';
  if(view==='live')setView('replay');
  if(comparison){$('compare-config').textContent=runTitle(comparison);$('compare-run').textContent=comparison.run_id;}
  $<HTMLInputElement>('timeline').max=String(duration(recording));$('manifest').textContent=JSON.stringify(recording.manifest,null,2);$('verdict').textContent=JSON.stringify(recording.verdict,null,2);$('key-moment').hidden = keyTime(recording) === null;status(bundled ? 'Portable replay loaded from target recordings.' : 'Recorded evidence loaded.');
 }catch(e){status(e instanceof Error?e.message:String(e));}
}
for (const name of ['live', 'replay', 'split'] as const) $(name).addEventListener('click', () => {
 setView(name);
 if (name === 'split' && $<HTMLSelectElement>('run').value && $<HTMLSelectElement>('compare').value)
  void loadSelected();
});
$('evidence-link').addEventListener('click', () => { $<HTMLDetailsElement>('evidence').open = true; });
$('load').addEventListener('click',loadSelected);$('zoom').addEventListener('click',()=>{full=!full;$('zoom').setAttribute('aria-pressed',String(full));$('zoom').textContent=full?'Follow shuttle':'Full route';});
$('play').addEventListener('click',()=>{if(!recording){status('Load a recorded run first.');return;}if(position>=duration(recording))position=0;playing=!playing;$('play').textContent=playing?'Pause recording':'Play recording';});
$('key-moment').addEventListener('click', () => {
 if (!recording) return;
 position = keyTime(recording) ?? 0;
 playing = false;
 $('play').textContent = 'Play recording';
});
$('timeline').addEventListener('input',()=>{position=Number($<HTMLInputElement>('timeline').value);playing=false;$('play').textContent='Play recording';});
$('file').addEventListener('change',async()=>{const file=$<HTMLInputElement>('file').files?.[0];if(!file)return;try{recording=validateRecording(JSON.parse(await file.text()));position=0;setView('replay');$<HTMLInputElement>('timeline').max=String(duration(recording));$('manifest').textContent=JSON.stringify(recording.manifest,null,2);$('verdict').textContent=JSON.stringify(recording.verdict,null,2);$('key-moment').hidden = keyTime(recording) === null;status('Local recording loaded.');}catch(e){status(String(e));}});
function connect(){const ws=new WebSocket('ws://127.0.0.1:8765');ws.onopen=()=>{$('connection').textContent='Relay connected';$('connection').className='connection connected';};ws.onmessage=ev=>{try{const value=JSON.parse(ev.data);if(value.type==='event'){liveEvents.push(value);liveEvents=liveEvents.slice(-100);return;}if(!value.ego)return;if (view === 'live') $('view-label').textContent = 'LIVE';
 $('connection').textContent = 'Relay connected';
 $('connection').className = 'connection connected';
 live=value;lastLiveAt=performance.now();if(live!.tick<lastTick){liveTrail=[];liveEvents=[];}if(live!.tick!==lastTick){liveTrail.push([live!.ego.x,live!.ego.y]);if(liveTrail.length>3000)liveTrail.shift();lastTick=live!.tick;}}catch{status('Relay sent an unreadable frame.');}};ws.onclose=()=>{$('connection').textContent='Relay disconnected';$('connection').className='connection';setTimeout(connect,2000);};ws.onerror=()=>ws.close();}
function animate(now:number){const dt=Math.min(.1,(now-lastAnimation)/1000);lastAnimation=now;let f:Frame|null=null;
 if(view==='live'){f=live;draw($('street'),f,liveTrail,f?lastProposal(null,f):null);}else if(recording){if(playing){position=Math.min(duration(recording),position+dt*Number($<HTMLSelectElement>('rate').value));if(position===duration(recording)){playing=false;$('play').textContent='Play recording';}}f=frameAt(recording,position);draw($('street'),f,trailAt(recording,f),lastProposal(recording,f));$<HTMLInputElement>('timeline').value=String(position);$('time').textContent = `${position.toFixed(2)} / ${duration(recording).toFixed(1)} s`;
 $<HTMLInputElement>('timeline').setAttribute('aria-valuetext', `${position.toFixed(2)} seconds`);if(view==='split'&&comparison){const other=frameAt(comparison,position);draw($('street-compare'),other,trailAt(comparison,other),lastProposal(comparison,other));}}
 else draw($('street'),null,[],null);
 if(view==='split'&&!comparison)draw($('street-compare'),null,[],null);
 if(now-lastTextUpdate>250){updateText(f,view==='live'?null:recording);lastTextUpdate=now;if(view==='live'&&lastLiveAt&&now-lastLiveAt>2000){$('connection').textContent='Target telemetry stale';$('connection').className='connection';$('view-label').textContent='LIVE · STALE';}}
 // Reduced-motion users choose playback explicitly; no autonomous replay starts.
 requestAnimationFrame(animate);
}
async function runs(){try{const list=await get<{id:string;config:string;scenario:string}[]>('/runs');for(const id of ['run','compare']){const select=$<HTMLSelectElement>(id);for(const r of list){const option=document.createElement('option');option.value=r.id;const bundledRun = bundled?.records.find(run => run.run_id === r.id);
 option.textContent = bundledRun ? runTitle(bundledRun) : `${r.config} · ${scenarioTitles[r.scenario] ?? r.scenario} · ${r.id}`;select.append(option);}}}catch{status('Start the local relay to browse recorded evidence. You can also open an exported replay file.');}}
async function initialize() {
 if (bundled) {
  $('live').hidden = true;
  $('connection').textContent = 'Offline replay';
  $('connection').classList.add('offline');
  showPolicy(bundled.policy);
  setView('replay');
 } else {
  connect();
 }
 await runs();
 if (bundled && bundled.records.length) {
  if (bundled.records[1]) $<HTMLSelectElement>('compare').value = bundled.records[1].run_id;
  $<HTMLSelectElement>('run').value = bundled.records[0].run_id;
  await loadSelected();
 }
}
void initialize();
requestAnimationFrame(animate);
if(reducedMotion.matches)playing=false;
