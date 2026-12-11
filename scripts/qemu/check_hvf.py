#!/usr/bin/env python3
"""Try booting the frozen secure image with HVF and time it only if it boots."""
from pathlib import Path
import json
import os
import subprocess
import time

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / 'results/spikes'


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    version = subprocess.check_output(['qemu-system-aarch64', '--version'], text=True)
    result = {'qemu': version.splitlines()[0], 'accelerator': 'hvf', 'cpu': 'host'}
    if (ROOT / 'image/.qemu.pid').exists():
        raise SystemExit('Stop the prior guest before testing HVF')

    with (OUT / 'hvf-boot.log').open('w') as boot:
        proc = subprocess.Popen(['bash', 'scripts/qemu/run_qnx.sh', '--hvf'],
                                cwd=ROOT, stdin=subprocess.DEVNULL, stdout=boot,
                                stderr=subprocess.STDOUT,
                                env={**os.environ, 'GDN_IMAGE': str(ROOT / 'image/secure')})
        try:
            ready = False
            deadline = time.monotonic() + 45
            while proc.poll() is None and time.monotonic() < deadline:
                try:
                    probe = subprocess.run(
                        ['bash', 'scripts/qemu/ssh_target.sh', 'cat /proc/boot/guardian-image'],
                        cwd=ROOT, capture_output=True, text=True, timeout=3)
                    if probe.returncode == 0 and probe.stdout.strip() == 'secure':
                        ready = True
                        break
                except subprocess.TimeoutExpired:
                    pass
                time.sleep(1)
            result.update(booted=ready, boot_exit=proc.poll())
            if ready:
                with (OUT / 'rollout-hvf.csv').open('w') as csv_file:
                    benchmark = subprocess.run(['bash', 'scripts/bench_rollout.sh'], cwd=ROOT,
                                               stdout=csv_file, text=True, timeout=180)
                result['benchmark_exit'] = benchmark.returncode
        except subprocess.TimeoutExpired:
            result['benchmark_timed_out'] = True
        finally:
            if proc.poll() is None:
                proc.terminate()
                try:
                    proc.wait(timeout=7)
                except subprocess.TimeoutExpired:
                    proc.kill()
                    proc.wait()
            pidfile = ROOT / 'image/.qemu.pid'
            if pidfile.is_file() and pidfile.read_text().strip() == str(proc.pid):
                pidfile.unlink()

    log = (OUT / 'hvf-boot.log').read_text(errors='replace')
    result['boot_log'] = 'hvf-boot.log'
    result['boot_log_tail'] = log.splitlines()[-8:]
    (OUT / 'hvf-check.json').write_text(json.dumps(result, indent=2) + '\n')
    print(json.dumps(result, indent=2))


if __name__ == '__main__':
    main()
