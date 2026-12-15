# QNX Guardian

QNX Guardian is a low-speed shuttle simulation on QNX 8.0. The driving agent proposes maneuvers, the supervisor checks them, and the controller applies the accepted command to a simulated plant. A separate observer records ground truth for a Python oracle and a local street-view dashboard.

The supervisor receives bridge heartbeats on a dedicated channel under the
same QNX process-type policy. Before dispatching a validated command it
checks that the bridge and operating mode are current and that the snapshot
is still inside the rollout deadline.

The QNX Software Development Platform and license are installed in the OrbStack amd64 machine `qnx`, under `~/qnx800`. The ARM64 guest runs on the Mac through QEMU. The current build uses the existing tools and image inputs.

## Try the red light test

Open the [demo guide](docs/console-demo.md) to replay a recorded QNX 8.0 decision without an SDK or model key. From a checkout with Node and Python 3, run these commands and open `submission/Guardian-Red-Light.html` in a browser.

```sh
npm ci --prefix host/dashboard
npm run build --prefix host/dashboard
python3 scripts/package_console_replay.py
```

For the interactive console on a configured target, run `bash scripts/console.sh` after building and open [QNX Guardian](http://127.0.0.1:8767). Replay uses recorded data. Manual drive sends your proposals through the same supervisor as the AI. Live AI uses Groq quota.

## Run locally

From this folder, use `make host-tests` for the model, geometry, rollout and oracle checks, and `make target` to cross-compile the default GD configuration. Use the existing `.venv` for the Python commands below. For a fresh checkout, create it with `python3 -m venv .venv` and run `.venv/bin/python -m pip install -r requirements.txt`. Install the dashboard dependencies with `npm ci --prefix host/dashboard`. Guest tests require a licensed QNX 8 ARM64 image prepared with the Guardian secure policy in `image/secure/`. The image and SDK are supplied separately.

```sh
# Terminal 1: boot the secure guest
GDN_IMAGE="$PWD/image/secure" bash scripts/qemu/run_qnx.sh --tcg

# Terminal 2: start the local telemetry and replay server
.venv/bin/python host/relay/udp_to_ws.py

# Terminal 3: build, deploy and record an Act 1 attempt
make run CONFIG=GD SCEN=act1_overtake

# Optional: open http://127.0.0.1:5178/
make dashboard
```

The runner prints the result folder. Its `manifest.json` identifies the boot policy and artifacts, `planner.jsonl` shows each decision, and `verdicts.json` records the oracle outcome and any integrity failures. Use Replay in the dashboard to inspect a recording. The dashboard has no control path to the guest.

The target priority probe observed a ceiling of 63 for `ai_t` and `EPERM` for higher tested requests. The experiment campaign and reliability gates are tracked in the [claims ledger](docs/claims.md). See [decisions](docs/decisions.md) for timing conditions and implementation changes, and [limitations](docs/limitations.md) for what the simulation measures.

See the [build status](docs/status.md) for the handoff checklist and open release gates.

## Demo and evidence

Start with the [phase report](docs/qnx-phase-report.md) and [public evidence](results/evidence/README.md) for recorded results. In a separately built local demo package, open `submission/Guardian-Replay.html` directly in a browser for an offline
replay. It includes the lane rejection, QNX policy inspection and the bridge
termination, restart and hang recordings. The 56-second video uses frames
from those recordings, and the evidence archive has the full-rate streams.
The replay uses about twenty visual frames per second.

To record the full stop and restart sequence in the secure guest:

```sh
bash scripts/run_exp.sh GD empty --duration 24 --fault ai_crash --fault-at 10 --recover
bash scripts/capture_policy_evidence.sh
```

The runner checks that the shuttle stops before restarting the bridge, that a
new process submits a fresh accepted proposal and that the shuttle moves only
after approval. The hardware and scheduling timings are observed values.
The long timing and reliability campaigns are follow-up work for this demo.

With the secure guest and relay running, the focused crosswalk and service
recovery checks can be repeated using the existing build.

```sh
bash scripts/run_exp.sh GD crosswalk_approach --no-build
.venv/bin/python scripts/run_recovery_matrix.py
```

The crosswalk requires reduced mode, a clear crossing and a passing property
verdict. The matrix records each case and all three braking times in a dated
JSON report. Use `--case` to select specific service failures.
For repeated pedestrian entries during a bridge suspension, run
`bash scripts/run_scheduled_crosswalk.sh --close-crossing --repeat 3` on the
same secure guest.
The administrative fixture schedules suspension against the guest plant clock.

Run the frozen maneuver suite, isolated rollout benchmark, and video
repeatability gate on the same secure guest:

```sh
bash scripts/run_exp.sh GD maneuver_validation --no-build
mkdir -p results/spikes
bash scripts/bench_rollout.sh >results/spikes/rollout-core-suite.csv
bash scripts/verify_target_dynamics.sh
.venv/bin/python scripts/run_release_gate.py
```

For an exact 20-attempt Act 1 batch on the current image, use
`scripts/run_release_gate.py --case act1 --streak 20 --attempts 20` with
the same Python interpreter. The report preserves each attempt, including
any invalid capture. `scripts/summarize_acceptance.py` converts this report
to the portable `Acceptance.md` format.

The gate records consecutive passes for Act 1, bridge hang, and bridge
recovery. It verifies that the deployed binaries stay fixed and records
invalid trials in the report.

For functional repeatability with QEMU's instruction-counted clock, boot
the guest with `--icount` and run the gate with `--clock-mode virtual`.
Keep those guest-clock results distinct from the wall-clock timing budget.

For rebuilding the web package, build the Vite dashboard and run
`scripts/package_demo.py` with the three passing run directories. An optional
`--crosswalk` run adds its scorecard result and full-rate streams to the
evidence archive. Use `--recovery-matrix` to include a passing matrix report
and its recordings. `--maneuver-corpus` includes a passing scripted validation
recording and `--rollout-timings` includes the four-case timing report.
`--release-gate` includes a streak report when it contains the selected demo
recordings.
The optional `scripts/render_demo.py` step needs Pillow and FFmpeg. The source
is available under [Apache-2.0](LICENSE). The QNX SDK, disk image and guest SSH
credentials are installed separately and are outside the project license.
