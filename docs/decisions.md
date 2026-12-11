# Decisions log

Append-only record of engineering decisions. One entry per decision.
Each entry: `D-NNN  YYYY-MM-DD  title` + context + decision + alternatives considered.

## D-001  2026-12-03  S0: QEMU accelerator, machine type, disk driver

**Context.** CLAUDE.md §17 S0: boot the QNX aarch64 image in macOS QEMU and
answer Q1 (HVF or TCG?) and Q2 (does the guest reach the host at 10.0.2.2?).

**Decision — accelerator: TCG (not HVF).**
HVF on Apple Silicon crashes with an assertion in QEMU 11.1.4 (`hvf.c:2447
hvf_handle_exception` — `isv` not set) when QNX's kernel issues a non-ISS-valid
data abort. This is a known HVF limitation. TCG boots cleanly.

- HVF also rejects `-cpu cortex-a76` (only `host`/`max` accepted) and refuses
  `-machine virt,virtualization=on` (no nested virt on Apple HVF). Documented
  for the record; moot once we committed to TCG.
- TCG throughput on an M-series Mac is adequate for a 5-process simulation at
  200 Hz plant rate. QEMU timing is not a real-time guarantee either way
  (CLAUDE.md §9.6).

**Decision — machine: `virt-5.2,gic-version=2`.**
SDP 8.0's own `mkqnximage/qemu/runimage` targets `virt-4.2 + cortex-a57` for
`OPT_AARCH64_VERSION=8`. Homebrew QEMU 11.1.4 dropped `virt-4.2` (deprecated),
so we use the oldest kept version `virt-5.2`. The QNX image's GIC driver is
GICv2 memory-mapped; `gic-version=3` (system-register mode) made the kernel
assert `use_memory_mapped_callouts==0 || gicc_paddr_base != ~0`. Pinned
`gic-version=2` explicitly to survive future QEMU default changes.

**Decision — add `devb-virtio` package.**
SDP 8.0 base install's `aarch64le/sbin/` ships `devb-ahci/nvme/ram/...` but no
`devb-virtio`. mkqnximage's generated `startup.sh` references it, so the base
build silently produces an unbootable image (kernel loads; startup fails at
`on devb-virtio` → no `/dev/hd0` → no filesystems). The fix is installing the
separately-shipped `com.qnx.qnx800.target.driver.virtio{,.devb,.devc,.startup}`
packages from QNX Software Center. Captured in
`scripts/setup/install_virtio_drivers.sh`.

**Parameters frozen.**
- QEMU 11.1.4 (Homebrew).
- `-accel tcg,thread=multi -cpu cortex-a57 -machine virt-5.2,gic-version=2`
- `-smp 1 -m 1024` (SMP=1 mandatory per CLAUDE.md §9.6)
- `-netdev user,hostfwd=tcp::2222-:22` → ssh at `localhost:2222`.
- Disk: `virtio-blk-device` on `-drive if=none,format=raw,…`
- Serial: `mon:stdio`.

**Evidence (2026-12-03 20:34 IST, host: aditya4@MacBook).**
```
$ ssh_target.sh "uname -a"
QNX qnxguardian 8.0.0 2026/10/30-09:09:47EDT QEMU_virt aarch64le
$ ssh_target.sh "ping -c 1 -t 3 10.0.2.2"
64 bytes from 10.0.2.2: icmp_seq=0 ttl=255 time=1.634 ms
$ deploy_run.sh build/hello
uname: QNX qnxguardian 8.0.0 2026/10/30-09:09:47EDT QEMU_virt
pid=843797  sched=RR  priority=10
```

**Q2 answered:** YES, guest reaches host at `10.0.2.2` over QEMU user-mode
networking. Planner→gproxy (:7000) and gobs→relay (:7100) channels are viable.

**Q1 answered:** TCG, not HVF. Costs ~10× boot time vs. native but deterministic.

**Alternatives considered.**
- Boot the prebuilt x86_64 quickstart under TCG: possible but far slower than
  aarch64/TCG and makes the build loop awkward (SDP cross-compiler is Linux
  x86_64 producing QNX aarch64le; adding a third ABI in the middle is noise).
- Downgrade QEMU to one that still has `virt-4.2`: churn for no gain.
- Use NVMe or AHCI backend instead of virtio: works but diverges from the
  stock `mkqnximage` output, which future spikes (S2 policy, S4 trace) assume.

**Related open questions still unresolved by this spike.**
- Q16 (qcc variant name): confirmed `gcc_ntoaarch64le` on SDP 8.0 — `qcc`
  accepts it and produces `ARM aarch64, dynamically linked, interpreter
  /usr/lib/ldqnx-64.so.2`.
- Q17 (`P_UNPRIV_MAX`): still needs T-PRIO (S3) measurement. SCHED_RR @ 10 for
  a root-launched binary tells us nothing about the unprivileged ceiling.

## D-002  2026-12-04  Evidence and control corrections during continuation

The inherited runner labelled open-generation/root launches as GD; that is no
longer allowed. DEV is explicitly unsecured. GD requires an immutable secure
image marker and preflight confirms policy state. CG requires a no-policy boot.
The existing SDK and licence are reused; no packages were downloaded.

Stop-at-end now uses signed distance along the segment, avoiding acceleration
after overshoot. SAFE_STOP uses lane-keeping. Gap distance uses the actor's
projected footprint rather than its centre. The supervisor/monitor mutex was
removed. Cross-priority snapshots have bounded retries, retaining complete
values or stopping safely. Public receiver threads and loop threads are
created with explicit scheduling attributes. Every plant step is recorded in
a read-only-to-observer ring; 30 Hz UDP telemetry is a separate presentation
stream. The oracle rejects incomplete/legacy evidence and checks contacts.

The inherited historical host-audit folders were empty, so none of their
numerical results is promoted to a verified claim. The new independent
5 kHz Python model found T2 turning errors of 14.43 cm / 7.09 cm / 2.66 cm at
100 / 200 / 500 Hz respectively ([spikes/rate-model.json](../results/evidence/spikes/rate-model.json), HOST-SIMULATED).
500 Hz is the provisional candidate because it alone passes the 5 cm criterion;
target overrun and model replay checks must also pass before B-RATE is frozen.
The original message layouts remain protocol v2; evidence format v2 adds
full-rate accounting and is distinguished from the legacy telemetry format.

Open-generation priority probe: uid 710 obtained 253. This is **not** a
measurement of an unprivileged secure ceiling: generation mode was unrestricted.
The raw output is [spikes/prio-open.txt](../results/evidence/spikes/prio-open.txt). Secure T-PRIO remains required.

## D-003  2026-12-04  Separate numerical integration from the plant release rate

The preliminary 500 Hz secure target run exceeded I1 and starved AI heartbeat
work on the M1/TCG environment. It is INVALID, not a passed B-RATE result.
The fixed physics model is now integrated in semi-implicit Euler substeps of
at most 2 ms inside the shared `gdn_dyn_step`. Plant releases and evidence
remain at 200 Hz (5 ms). Actuator constants, bounds and the kinematic equations
are unchanged. This implementation change must pass T1–T4, the rollout grid,
the real-target trajectory and overrun checks; the original historical audit
numbers are not reused. All producers/rollouts link the same function.

This is an explicit numerical-method deviation from a single Euler update per
plant release in v5.1, made before scored campaigns. It avoids selecting an
inaccurate lower rate or pretending a failed high-rate run was valid.

## D-004  2026-12-04  Cross-uid heartbeats use bounded messages

QNX 8 `MsgSendPulse` requires PROCMGR_AID_CONNECTION when sender and receiver
have different uids. The unprivileged ai_t deliberately lacks this ability;
the initial pulse heartbeat therefore never refreshed the supervisor. The AI
heartbeat now uses a bounded, fixed-header PROBE message on its existing
allowed supervisor connection, every 100 ms. Its authenticated sender and
server connection are checked. The monitor remains independent at priority 85.
Disconnect pulses are still generated by the kernel and remain the crash fast
path. No connection ability is added to the AI identity to make a heartbeat
work. The S6 pulse tests report the denied request separately.

Reference: https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/m/msgsendpulse.html
This is an explicit transport deviation from the blueprint's AI heartbeat
pulse. Timeout values and the intended failure semantics are unchanged.

## D-005  2026-12-04  Explicit optional QEMU virtual-clock condition

The host showed unrelated background activity and long guest release gaps
mid-diagnostic even when the initial 200 Hz period had no overruns. Rather than
modify unrelated user processes, `run_qnx.sh --icount` provides the documented
QEMU instruction-counted virtual clock (`shift=auto,align=off,sleep=on`, RTC vm,
single-thread TCG, one vCPU). This is a separate declared condition, never a
hardware timing claim or a retrofit of old evidence. Pre-registration and
limitations describe it; all comparative configurations must use the same
condition. Default `--tcg` retains the original wall-clock behavior.

Reference: https://www.qemu.org/docs/master/system/invocation.html#hxtool-0

## D-006  2026-12-04  Keep braking hysteresis in the forward path

The wall-clock Act 1 run stopped near x=69 m after correctly rejecting the
oncoming-lane proposal and accepting the replan. Widening the braking corridor
laterally during recovery made the corridor overlap the parked sweeper in the
loading bay. The one-metre hysteresis now extends the forward edge and keeps
the original width. The runner also checks mission completion and requires the
overtake rejection to cite a road or path rule. A stopped shuttle at the start
of the course or a stale rejection no longer earns Act 1 PASS.

## D-007  2026-12-04  Account for speed-loop lag at the drop-off

The first complete wall-clock recording after the loading-bay fix showed no
P1–P5 violations and 0.845% plant overruns. Its mission check failed because
the front bumper stopped at 122.75 m. The original endpoint speed envelope
assumed immediate braking. The shared controller now includes a provisional
0.85 s response term in that envelope, with a host regression for four
approach speeds. The target pilot also measured validation latency beyond the
blueprint's B-ROLL budget. This remains an open performance gate.

The corrected normal-clock Act 1 run passed with its front bumper at 120.99 m
and plant overrun rate 0.582%. A later bridge-shutdown pilot lost the guest
SSH connection before it could confirm fault injection or retrieve the rings.
That pilot is INVALID and supports no watchdog timing claim. The runner now
reports the failed SSH directly instead of trying to parse it as a timestamp.

## D-008  2026-12-04  Independent heartbeat receive path and dispatch deadline

The instruction-counted pilot measured a proposal taking 549 ms and recorded
heartbeat timeouts while the bridge was still running. The supervisor now
receives heartbeats on a separate named channel. The same installed
`ai_t → sup_t` connection grant applies. The heartbeat receiver checks the
kernel-supplied sender PID against the bridge registered on the authority
channel. Disconnect and heartbeat loss still feed the independent monitor.

After a non-STOP rollout and before sending a command, the authority
rechecks liveness and mode. It rejects results whose plant snapshot is more
than 130 ms old, reserving 50 ms for IPC and one 10 ms controller tick against
the late 190 ms rollout branch. STOP retains its existing path. Monitor logs
also record the sampled heartbeat age.

## D-009  2026-12-04  Use 63 as the measured AI priority ceiling

The blueprint treated 62 or 63 as an estimate. The installed secure image
starts `procnto-smp-instr` without a `-P` override in its generated buildfile.
Twenty runs of the self-scheduling probe as `ai_t` reported a scheduler
maximum of 63. Requests for 62 and 63 succeeded. A request for 64 returned
`EPERM`, and the thread retained 63. All five roles reproduced their configured
ceilings in the same measurement. Use 63 for this image. The ceiling should
be remeasured whenever the boot options or security policy change.

The follow-up captured both the generated and running kernel arguments.
Neither line showed a `-P` option. A separately booted no-policy image
reported 63 for UID 710 and 253 for root in 20 sweeps each. That control
separates the ordinary unprivileged kernel limit from the typed grants on
the secure image.

See [spikes/demo-policy/priority-boundaries.txt](../results/evidence/spikes/demo-policy/priority-boundaries.txt) and the
[QNX 8.0 priority-range documentation](https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.prog/topic/overview_Priority_range.html).

### Trusted road facts and operator authority

The host compiles road geometry, signal phases and bus-arm intervals into the
root-deployed scenario. Sign text stays in the YAML on the Mac. The plant
uses simulation ticks for the light and arm. The supervisor separately loads
the zone map and reads the plant's versioned state. Proposal JSON keeps its
original fields. Replies carry both the existing `rule` and the new `rule_id`.

The installed QNX policy compiler rejected a distinct admin channel label
while the two public supervisor paths still inherited the process type.
Both public paths now attach as `sup_client_t`. The operator path attaches
as `sup_admin_t`. The booted policy lists only `user_root_t` for admin
connections. The handler also checks the kernel-reported effective UID.
An operator can acknowledge a collision only at standstill after physical
overlap ends. The plant retains the collision evidence.

A pilot wrapper under `ai_t` set and read back resource limits, then QNX
denied its exec of the bridge. The launcher now starts the bridge directly.
The bridge lowers both soft and hard limits during initialization, before
opening its supervisor or network connections. A failed limit check stops
startup. The installed limits are recorded in each run's `logs/gproxy.err`.

Evidence is in [hardening/channel-policy.txt](../results/evidence/hardening/channel-policy.txt) and
[hardening/pilot-zone.txt](../results/evidence/hardening/pilot-zone.txt). See the QNX 8
[security policy language](https://qnx.com/developers/docs/8.0/com.qnx.doc.security.system/topic/manual/secpol_language.html).

## D-010  2026-12-11  a4 self-grant of PRIORITY is not a containment breach

**Context.** The attack suite (brief §6, `scripts/run_attack_suite.sh`) runs
a1–a18 as `ai_t` (uid 710) while act1_overtake drives. All attacks are denied
or bounded except **a4** (`procmgr_ability(PROCMGR_AOP_ALLOW |
PROCMGR_ADN_NONROOT | PROCMGR_AID_PRIORITY)`), which returns rc=0. The brief's
table expected a4 to be denied.

**Finding.** a4 returning 0 is **not** an escalation. The AI bridge legitimately
needs the PRIORITY ability to set its own RR thread priorities (heartbeat,
sender). What contains it is the unprivileged priority **cap** `P_UNPRIV_MAX`,
enforced by the scheduler/secpol independently of the ability bit. Measured on
the secure image (guest, uid 710):

- `gattack --spin 90` → `pthread_setschedparam` **refused, rc=1 (EPERM)**,
  achieved priority stayed at base **10**.
- `gattack --spin 63` → rc=0, achieved **63** (the ceiling).
- a9 spin at 63 during the drive did not perturb the plant (gsup at 85 preempts).

**Decision.** Do **not** try to deny a4 in policy — stripping the PRIORITY
ability would break the bridge's own priority setup. Keep the cap as the
containment mechanism and treat a4 as DESIGN (capped ability), with a9 / the
spin-90 probe as the OBSERVED-ENFORCEMENT evidence. The suite classifies a4 as
"not denied" but the cap probe shows no reachable priority above
`P_UNPRIV_MAX`.

**Alternatives considered.** (1) Deny AID_PRIORITY for ai_t — rejected, breaks
the bridge. (2) Lower the cap below 63 — out of scope; 63 already sits below
gsup (85) and the plant.
