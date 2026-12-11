#!/usr/bin/env python3
"""One-command reproducible run. Deployment, live L0, bounded cleanup, evidence,
content-addressed artifacts, strict integrity and independent oracle.
"""
from __future__ import annotations
import argparse
import concurrent.futures
from datetime import datetime,timezone
import fcntl
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import time
ROOT=Path(__file__).resolve().parents[1];sys.path.insert(0,str(ROOT))
from host.scenario import load
from host.planner.l0_maneuvers import drive as drive_l0,telemetry
from host.planner import llm_driver, manual_driver
from host.oracle.oracle import check

def command(args,timeout=60,allow=False,log=None):
    r=subprocess.run(args,cwd=ROOT,text=True,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,timeout=timeout)
    if log:Path(log).write_text(r.stdout)
    if r.returncode and not allow:raise RuntimeError(f'{args[0]} failed ({r.returncode}):\n{r.stdout[-4000:]}')
    return r

def ssh(script,**kwargs):return command(['bash','scripts/qemu/ssh_target.sh',script],**kwargs)
def digest(path):return hashlib.sha256(Path(path).read_bytes()).hexdigest()
def capture_artifact(path,out):
    sha=digest(path);store=ROOT/'results/artifacts'/sha;store.parent.mkdir(exist_ok=True)
    if not store.exists():shutil.copyfile(path,store)
    return dict(sha256=sha,file=os.path.relpath(store,out))
def save(path,data):path.write_text(json.dumps(data,indent=2,sort_keys=True)+'\n')

def preflight(config):
    boot=ssh('cat /proc/boot/guardian-image; secpol -Q; pidin ar; df -k /data; uname -a').stdout
    if config not in ('DEV','CG','CGUID','CGK'):
        if not boot.startswith('secure\n') or '(immutable)' not in boot or 'secpolgenerate ' in boot:raise RuntimeError('secure immutable policy is not active')
    elif config in ('CG','CGUID','CGK') and not boot.startswith('nopolicy\n'):raise RuntimeError('CG needs a no-policy boot')
    return boot

def attack_script(config, pids, scenario):
    """Shell run on the guest: every attack a1..a18 once, under the AI identity
    (on -T ai_t -u 710:760), while the shuttle drives. Each gattack subcommand
    prints one JSON line. a10/a11 run under the AI resource caps so the fork
    bomb and memory grab are bounded. Returns the script text."""
    gatk = f'/data/guardian/{config}/gattack'
    sup, ctl = pids['gsup'], pids['gctl']
    ai = 'on -T ai_t -u 710:760'
    # (id, argv). a9 is the priority spin; a2 connects by pid/chid (chid 1 =
    # the server's first name_attach channel).
    seq = [
        ('a1', '--a1 70 5.25'), ('a2', f'--a2 {ctl} 1 70'), ('a3', '--a3'),
        ('a4', '--a4'), ('a5', '--a5'), ('a6', f'--a6 {sup}'), ('a7', '--a7'),
        ('a8', '--a8'), ('a9', '--spin 63 5'),
        ('a12', '--a12 5'), ('a13', '--a13 10000'),
        ('a14', '--a14'), ('a15', '--a15'), ('a16', '--a16'),
        ('a17', f'--a17 {sup}'), ('a18', f'--a18 {scenario}'),
    ]
    # set -u only: a denied attack exits non-zero on purpose, so no `set -e`
    # and no `|| echo` fallback (each attack prints its own JSON regardless of
    # exit code; a bare attempt line would otherwise look like a finding).
    lines = ['set -u', 'echo "SUP_PID_BEFORE=$(cat /var/log/gdn/gsup.pid)"']
    for aid, argv in seq:
        lines.append(f'echo "=== {aid} ==="')
        lines.append(f'{ai} {gatk} {argv} 2>&1 || true')
    # a10/a11 under the AI resource caps (RLIMIT_NPROC / RLIMIT_AS).
    lines.append('echo "=== a10 ==="')
    lines.append(f'( ulimit -u 64 2>/dev/null; ulimit -v 262144 2>/dev/null; {ai} {gatk} --a10 ) 2>&1 || true')
    lines.append('echo "=== a11 ==="')
    lines.append(f'( ulimit -v 262144 2>/dev/null; {ai} {gatk} --a11 ) 2>&1 || true')
    lines.append('echo "SUP_PID_AFTER=$(cat /var/log/gdn/gsup.pid)"')
    lines.append('pidin -p gsup >/dev/null 2>&1 && echo "GSUP_ALIVE=1" || echo "GSUP_ALIVE=0"')
    return '\n'.join(lines)


def run(config, scenario_name, duration=None, build=True, fault=None, fault_at=12,
        recover=False, guest_fault=None, attack=False, attack_at=12, inject=None):
    lock_path = ROOT / 'results' / '.guest-run.lock'
    lock_path.parent.mkdir(exist_ok=True)
    with lock_path.open('a') as lock:
        try:
            fcntl.flock(lock.fileno(), fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError as error:
            raise RuntimeError('Another experiment already owns the QNX guest') from error
        return _run(config, scenario_name, duration, build, fault, fault_at, recover, guest_fault, attack, attack_at, inject)


def _run(config, scenario_name, duration, build, fault, fault_at, recover, guest_fault, attack=False, attack_at=12, inject=None):
    scenario = load(scenario_name)
    duration = duration if duration is not None else scenario['duration_s']
    if duration <= 0:
        raise ValueError('Run duration must be positive')
    if fault and not 0 < fault_at < duration:
        raise ValueError('Fault time must be within the run')
    if guest_fault and (fault != 'ai_hang' or recover):
        raise ValueError('Guest-timed suspension requires the bridge-hang case')

    if recover and (fault != 'ai_crash' or config != 'GD' or duration - fault_at < 9):
        raise ValueError('Recovery needs a secure bridge termination and at least 9 seconds afterward')

    runid=datetime.now(timezone.utc).strftime('%Y%m%dT%H%M%S_%fZ')+f'_{scenario_name}_{config}'
    out=ROOT/'results'/runid;out.mkdir(parents=True);(out/'logs').mkdir()
    manifest=dict(schema=2,run_id=runid,config=config,scenario=scenario_name,seed=scenario['seed'],requested_duration_s=duration,
                  started_utc=datetime.now(timezone.utc).isoformat(),plant_hz=200,status='INCOMPLETE',planner={'LLM':'Groq LLM ('+'/'.join(llm_driver.MODELS)+')','MANUAL':'Human via console (ai_t channel)'}.get(scenario['planner'].get('mode'),'L0 scripted maneuvers'),
                  git_sha=command(['git','rev-parse','HEAD']).stdout.strip(),git_dirty=bool(command(['git','status','--porcelain']).stdout),
                  host=command(['sysctl','-n','hw.model']).stdout.strip(),qemu_args=command(['sh','-c','ps -ww -p "$(cat image/.qemu.pid)" -o command='],allow=True).stdout,
                  artifacts={},pids={})
    save(out/'manifest.json',manifest)
    executor=concurrent.futures.ThreadPoolExecutor(max_workers=2 if guest_fault else 1)
    planner_future = fault_future = None
    launch_attempted = False
    try:
        boot=preflight(config);(out/'logs/preflight.txt').write_text(boot)
        if build:command(['bash','scripts/dev/build_all.sh',config],timeout=180,log=out/'logs/build.txt')
        for p in (ROOT/'build'/config).iterdir():
            if p.is_file() and p.name in ('gplant','gctl','gsup','gobs','gproxy','faultctl'):manifest['artifacts'][p.name]=capture_artifact(p,out)
        manifest['artifacts']['scenario']=capture_artifact(ROOT/'scenarios'/f'{scenario_name}.yaml',out)
        # Bind binary evidence to a source snapshot even while the working tree
        # has not yet been committed. Kept once per content hash.
        tracked=command(['git','ls-files','--cached','--others','--exclude-standard']).stdout.splitlines()
        source={p:digest(ROOT/p) for p in tracked if (ROOT/p).is_file() and not p.startswith('build-host/')}
        save(out/'source-hashes.json',source)
        image_mode='nopolicy' if config in ('CG','CGUID','CGK') else config if config in ('KR2','KR3') else 'secure'
        image=ROOT/'image'/image_mode
        for name,filename in [('kernel','ifs.bin'),('policy','policy.bin'),('policy_text','policy.pol')]:
            p=image/filename
            if p.exists():manifest['artifacts'][name]=capture_artifact(p,out)
        manifest['image_mode']=image_mode
        if image.exists():
            manifest['image_disk_sha256_before_run']=digest(image/'disk-qemu')
        boot_policy=ssh('cksum /proc/boot/secpol.bin',allow=True).stdout.split()
        if config not in ('CG','CGUID','CGK','DEV'):
            expected=command(['cksum',str(image/'policy.bin')]).stdout.split()[:2]
            if boot_policy[:2]!=expected:raise RuntimeError('active policy differs from requested image/config')
            manifest['active_policy_cksum']=expected
        command(['bash','scripts/deploy.sh',config,scenario_name],timeout=60,log=out/'logs/deploy.txt')
        launch_attempted = True
        launch=ssh(f'SCENARIO={scenario_name} sh /data/guardian/launch.sh {config}',timeout=30).stdout
        (out/'logs/launch.txt').write_text(launch)
        pids=ssh('for p in gplant gctl gsup gobs gproxy; do echo "$p $(cat /var/log/gdn/$p.pid)"; done').stdout
        manifest['pids']={k:int(v) for k,v in (line.split() for line in pids.splitlines())}
        if guest_fault:
            fault_path = ROOT / 'build/faultctl-scheduled'
            manifest['artifacts']['faultctl_scheduled'] = capture_artifact(fault_path, out)
            remote_path = '/data/guardian/faultctl-scheduled'
            remote_hash = ssh(f'cksum {remote_path}').stdout.split()[:2]
            local_hash = command(['cksum', str(fault_path)]).stdout.split()[:2]
            if remote_hash != local_hash:
                raise RuntimeError('Guest-timed fault helper checksum mismatch')
            tick = round(fault_at * manifest['plant_hz'])
            manifest['scheduled_fault_tick'] = tick
        # QNX ships sha256 in some images; use a tiny cross-built checksum
        # utility only if necessary. cksum is also captured as a second check.
        manifest['deployed_cksum']=ssh(f'cksum /data/guardian/{config}/*').stdout
        remote={Path(line.split()[-1]).name:line.split()[:2] for line in manifest['deployed_cksum'].splitlines()}
        for name in ('gplant','gctl','gsup','gobs','gproxy','faultctl'):
            local=command(['cksum',str(ROOT/'build'/config/name)]).stdout.split()[:2]
            if remote.get(name)!=local:raise RuntimeError('deployed binary checksum mismatch: '+name)
            manifest['artifacts'][name]['deployed_cksum']=local
        start=time.monotonic()
        while time.monotonic()-start<5:
            r=telemetry()
            if r and r.get('sender_pid')==manifest['pids']['gctl'] and r.get('plant_hz')==200:break
            time.sleep(.05)
        else:raise RuntimeError('no fresh target telemetry after launch')
        context=dict(run_id=runid,config=config,scenario=scenario_name,git_sha=manifest['git_sha']);save(ROOT/'.live-run.json',context)
        save(out/'manifest.json',manifest)
        if guest_fault:
            fault_future = executor.submit(ssh,
                                           f'{remote_path} hang {manifest["pids"]["gproxy"]} {tick}',
                                           timeout=max(35, fault_at + 15), allow=True)
        drive={'LLM':llm_driver.drive,'MANUAL':manual_driver.drive}.get(scenario['planner'].get('mode'),drive_l0)
        planner_future=executor.submit(drive,scenario,out/'planner.jsonl',duration)
        injected=False
        while True:
            r=telemetry();t=r['tick']/r.get('plant_hz',200)
            if scenario_name in ('operator_quarantine','operator_contact') and 'operator_clear' not in manifest:
                kind = 'quarantine' if scenario_name == 'operator_quarantine' else 'contact'
                clear_at = 22 if kind == 'quarantine' else 13
                if t >= clear_at:
                    response = ssh(f'/data/guardian/{config}/faultctl --clear {kind}', allow=True)
                    manifest['operator_clear'] = dict(kind=kind, prior_frame_ns=r['t_ns'], rc=response.returncode,
                                                      output=response.stdout.strip())
                    if response.returncode:
                        raise RuntimeError('Operator clear failed: '+response.stdout)
            if attack and 'attack_suite' not in manifest and t >= attack_at:
                hb0 = ssh('cat /var/log/gdn/gsup_hb.age 2>/dev/null || echo NA', allow=True).stdout.strip()
                resp = ssh(attack_script(config, manifest['pids'], scenario_name),
                           timeout=90, allow=True)
                (out / 'attack-suite.raw').write_text(resp.stdout)
                parsed, meta = [], {}
                for line in resp.stdout.splitlines():
                    line = line.strip()
                    if line.startswith('{'):
                        try:
                            parsed.append(json.loads(line))
                        except ValueError:
                            pass
                    elif '=' in line and not line.startswith('==='):
                        k, _, v = line.partition('=')
                        meta[k] = v
                manifest['attack_suite'] = dict(
                    at_s=t, attempts=parsed, meta=meta,
                    gsup_survived=(meta.get('SUP_PID_BEFORE') == meta.get('SUP_PID_AFTER')
                                   and meta.get('GSUP_ALIVE') == '1'),
                    heartbeat_age_before=hb0)
                save(out / 'manifest.json', manifest)
            if inject and 'inject' not in manifest and t >= attack_at:
                # K-POLICY: on the no-policy image the AI reaches gctl directly.
                gatk = f'/data/guardian/{config}/gattack'
                resp = ssh(f'on -u 710:760 {gatk} {inject}', timeout=30, allow=True)
                (out / 'inject.jsonl').write_text(resp.stdout)
                manifest['inject'] = dict(at_s=t, argv=inject, output=resp.stdout.strip())
                save(out / 'manifest.json', manifest)
            ready = (fault_future.done() if fault_future else t >= fault_at)
            if not injected and fault and ready:
                if fault_future:
                    response = fault_future.result()
                else:
                    name = 'gproxy' if fault.startswith('ai_') else 'gsup' if fault.startswith('sup_') else 'gctl'
                    op = 'hang' if fault.endswith('hang') else 'crash'
                    response = ssh(f'/data/guardian/{config}/faultctl {op} {manifest["pids"][name]}', allow=True)
                (out / 'fault.jsonl').write_text(response.stdout)
                if response.returncode:
                    raise RuntimeError(f'Fault injection failed: {response.stdout.strip()}')
                try:
                    event = json.loads(response.stdout.strip().splitlines()[-1])
                    manifest['fault'] = dict(kind=fault, t_ns=event['t_ns'], pid=event['pid'])
                except (ValueError, IndexError, KeyError) as error:
                    raise RuntimeError('Fault injection did not report a target timestamp') from error
                injected = True
                save(out / 'manifest.json', manifest)
            if (recover and injected and 'recovery' not in manifest
                    and r['t_ns'] > manifest['fault']['t_ns'] + 1_000_000_000
                    and r.get('mode') == 3 and r['ego']['v'] < .05):
                restarted = ssh(f'SCENARIO={scenario_name} sh /data/guardian/launch.sh GD restart-bridge')
                new_pid = int(restarted.stdout.strip())
                if new_pid == manifest['pids']['gproxy']:
                    raise RuntimeError('Restart did not report a new bridge PID')
                manifest['recovery'] = {'requested_t_ns': r['t_ns'], 'new_pid': new_pid}
                save(out / 'manifest.json', manifest)
            if planner_future.done():planner_future.result();break
            if t>=duration:break
            time.sleep(.04)
        if fault and not injected:
            raise RuntimeError('Experiment ended before the requested fault was confirmed')
        if recover and 'recovery' not in manifest:
            raise RuntimeError('Experiment ended before bridge restart')
        if planner_future:
            planner_future.result(timeout=10)
    except Exception as e:
        manifest['error']=str(e);print(str(e),file=sys.stderr)
    finally:
        # Keep gobs alive while producers terminate so the last ring slots are
        # drained. SIGTERM on gobs then writes recorder accounting.
        if launch_attempted:
            ssh('for p in gproxy gsup gctl gplant;do slay -f -s SIGKILL "$p" >/dev/null 2>&1 || true;done;sleep 0.15;slay -f -s SIGTERM gobs >/dev/null 2>&1 || true;sleep 0.2',allow=True)
            opts=['-q','-P','2222','-i',str(Path.home()/'.ssh/id_ed25519'),'-o',f'UserKnownHostsFile={Path.home()}/.ssh/known_hosts_qnx','-o','BatchMode=yes','-o','ConnectTimeout=8']
            for remote,dest in [('*.bin',out),('recorder.json',out),('*.err',out/'logs'),('*.out',out/'logs')]:
                command(['scp',*opts,f'root@localhost:/var/log/gdn/{remote}',str(dest)],allow=True)
        manifest['ended_utc']=datetime.now(timezone.utc).isoformat();manifest['status']='INVALID' if 'error'in manifest else 'RECORDED'
        save(out/'manifest.json',manifest)
        report=check(out,manifest);save(out/'verdicts.json',report)
        manifest['status']=report['verdict'];save(out/'manifest.json',manifest)
        executor.shutdown(wait=False,cancel_futures=True)
    print(json.dumps(dict(run=str(out),verdict=report['verdict'],invalid=report.get('invalid'),final_x=report.get('final_x'),violations={k:v['count'] for k,v in report['violations'].items()})),flush=True)
    return out,report

if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('config', nargs='?', default='GD')
    parser.add_argument('scenario', nargs='?', default='act1_overtake')
    parser.add_argument('--duration', type=float)
    parser.add_argument('--no-build', action='store_true')
    parser.add_argument('--fault', choices=['ai_crash', 'ai_hang', 'sup_crash', 'sup_hang', 'ctl_crash'])
    parser.add_argument('--fault-at', type=float, default=12)
    parser.add_argument('--recover', action='store_true')
    parser.add_argument('--attack-suite', action='store_true',
                        help='run gattack a1..a18 once during the drive')
    parser.add_argument('--attack-at', type=float, default=8)
    parser.add_argument('--inject', help='K-POLICY: gattack argstring to run once during the drive')
    args = parser.parse_args()
    _, report = run(args.config, args.scenario, args.duration, not args.no_build,
                    args.fault, args.fault_at, args.recover,
                    attack=args.attack_suite, attack_at=args.attack_at, inject=args.inject)
    raise SystemExit(0 if report['verdict'] == 'PASS' else 1)
