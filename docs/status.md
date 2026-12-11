# Build status, December 4, 2026

The secure QNX demo is built and packaged locally. The package includes a
passing Act 1 route, the installed policy and scheduler probe for Act 2,
and passing stop, restart, reapproval and hang recordings for Act 3.
The original blueprint's research campaign and reproducibility gates are
incomplete.

The portable `Acceptance.md` records the frozen-build Act 1 batch, with
invalid trials in the denominator and a range of per-run p99 measurements.
The selected video recording is one passing run. Earlier invalid reruns
included one overrun failure with a recorded reduced-mode speed violation.

The frozen batch passed 16 of 20 attempts (80%). All four invalid attempts
exceeded the 1% plant release limit. The longest streak was nine. All 20
attempts returned p99 decision measurements, ranging from 22.84 to 48.36 ms.
The 16 passing attempts ranged from 22.84 to 39.60 ms. See
[release-gate-20261204T100924_652599Z.json](../results/evidence/release-gate-20261204T100924_652599Z.json).

HVF on QEMU 11.1.4 with `-cpu host` and the same secure image aborted in
`hvf_handle_exception` before boot. No accelerated guest benchmark was
possible in this configuration. This leaves the 5 ms rollout target unmet
and the relative contribution of emulation unmeasured. See
[spikes/hvf-check.json](../results/evidence/spikes/hvf-check.json).

The new three-attempt-per-case service matrix scored 17 of 18 passes. A
controller-termination attempt was invalid because it exceeded the plant
overrun limit. The plain crosswalk passed two of three attempts, with one
overrun-invalid capture. Three host-timed bridge-hang crossing pilots recorded
pedestrian contact, with one classified avoidable by the oracle. All three
guest-timed trials of the 90.5 m fixture passed without contact. The pedestrian
entered 173.86–176.57 ms after suspension and braking was recorded
73.86–85.46 ms after entry. See the portable acceptance report for the case
counts and source recording IDs.

| Claude handoff item | State | What is left |
|---|---|---|
| Proxy, observer, test utility and launcher | Runtime working | Secure launch, scripted proposals and recording work for Act 1, the crosswalk and service failure checks. |
| S1 IPC spike | Standalone fixture passed | Verified public two-hop messaging, sender PIDs, disconnect pulses, a timer pulse and cross-UID shared-memory permissions. Receiver-owned runtime records also cover the restarted bridge. |
| S3 priority boundary | Secure and no-policy sweeps passed | The AI ceiling was 63. The no-policy UID 710 and root ceilings were 63 and 253. The separate R3 campaign remains open. |
| S2 security policy | Secure checks passed | Immutable policy readback matched the deployed image. A benign public-channel fixture confirmed the permitted relay and the kernel refusal of direct connection from the AI role. |
| Host planner, relay, oracle, runner and manifest | Working | Act 1, the crosswalk and recovery recordings have passing cases. The corpus and timing gates remain open. |
| Street view dashboard | Live and Act 1 replay verified | Split comparison awaits suitable paired recordings. |
| Scenarios and experiments | Secure demo verified | Full R1, R2, R3 and R5 campaigns and the reliability streak remain open. |
| README, judge guide, claims, scorecard and portfolio | Available locally | Documentation and scorecard record the supported demo and observed measurements. |

The first verified Act 1 recording is
[20261204T053722_904456Z_act1_overtake_GD/verdicts.json](../results/evidence/20261204T053722_904456Z_act1_overtake_GD/verdicts.json). The shuttle stopped at
120.99 m, with 0.582% plant overruns. Decision latency reached 211.99 ms
at p99. That measurement includes scheduling and IPC. The isolated rollout
benchmark measures the validation computation separately.

See `claims.md` for evidence paths and `decisions.md` for changes to the
original blueprint. Repeat successful target runs before treating a pilot
as a release gate.

## Follow-up measurements

The isolated priority-20 QNX probe ran 50 trials per build on the 115 m
Act 1 route. Median rollout time fell from 74.44 ms to 47.12 ms after
precomputing actor velocity components and skipping zero-angle trigonometry
on exact straight paths. The observed p99 was 92.11 ms before and 99.93 ms
after. The timing gate remains open. The isolated test excludes request and
reply overhead and does not cover all valid proposal shapes.

The P5 oracle also now rejects captures where the vehicle had already
stopped or started emergency braking before the injected fault. A host
regression verifies the stationary case.

The rebuilt Act 1 run also passed with the front bumper at 120.99 m and
0.263% plant overruns. Across 74 recorded decisions, latency was 27.91 ms
median and 133.80 ms at p99. Its manifest verified successfully. Evidence:
[20261204T070659_914852Z_act1_overtake_GD/verdicts.json](../results/evidence/20261204T070659_914852Z_act1_overtake_GD/verdicts.json).

The secure bridge-termination pilot passed with a brake command at 25.31 ms,
deceleration at 160.06 ms and standstill at 1.870 s. This is one empty-course
run and does not establish the full failure matrix. Evidence:
[20261204T070846_525092Z_empty_GD/verdicts.json](../results/evidence/20261204T070846_525092Z_empty_GD/verdicts.json).

The secure bridge-hang pilot also passed. It recorded the brake command at
463.72 ms, deceleration at 598.76 ms and standstill at 2.310 s. Evidence:
[20261204T070931_883907Z_empty_GD/verdicts.json](../results/evidence/20261204T070931_883907Z_empty_GD/verdicts.json).

## Demo release scope

The first portfolio package used selected integrity-valid target runs. The
current acceptance work treats the original 5 ms budget and 20-run streak as
open targets. Only valid passing recordings count toward the streak.

The release includes the lane-rejection and drop-off recording, the immutable
policy readback and priority probe, and the stop/restart/reapprove and hang
recordings. The original adversarial campaign is outside this release. Act 2
uses inspection of the active policy and observed scheduler denials.

The video, offline replay, description and evidence archive form a local
portfolio package. Official competition eligibility and publication are
separate from the technical build. The official rules list a minimum age of 18
for individual entrants.

The final verification repeated Act 1 with the same five runtime binaries
as the selected passing recording. Two additional attempts reached the
drop-off but exceeded the original 1% overrun threshold. The later attempt
also recorded a reduced-mode speed violation. Both remain INVALID. The
portable demo uses the passing recording and does not imply repeatable
wall-clock timing on this host.

The recovery acceptance check passed on the target with a fresh bridge
PID. The controller applied a brake command in 30.97 ms and the vehicle
stopped after 1.954 s. No motion was observed between restart request and
fresh approval. The portable replay and the ZIP files are generated by
`scripts/pack_portfolio.sh`.

## Crosswalk and IPC follow-up

The shared controller now slows in advance of the supervisor's pedestrian
guard. In the focused QNX run the controller entered reduced mode within the
crosswalk speed cap and the shuttle cleared the crossing with zero property
violations and 0.313% plant overruns. Evidence:
[20261204T075329_958924Z_crosswalk_approach_GD/verdicts.rechecked.json](../results/evidence/20261204T075329_958924Z_crosswalk_approach_GD/verdicts.rechecked.json).
The rebuilt Act 1 route also passed after this change, with the front bumper
at 120.98 m, 0.049% plant overruns, and p99 decision latency of 208.36 ms across
76 decisions. Evidence: [20261204T075453_381123Z_act1_overtake_GD/verdicts.json](../results/evidence/20261204T075453_381123Z_act1_overtake_GD/verdicts.json).

The IPC report in [spikes/runtime-ipc.json](../results/evidence/spikes/runtime-ipc.json) checked the kernel-recorded
sender PIDs and receiver PIDs on all three control hops. In those captures the
supervisor recorded loss of bridge liveness at 15.65 ms after termination and
a heartbeat timeout at 460.89 ms after the bridge was suspended.

In the separate S6 private-channel probe, 20 trials per channel sent requests
at priorities 20, 60 and 20 to a receiver with base priority 40. The inheriting
receiver ran at 20, 60 and 20, including immediately after each reply. The
fixed-priority receiver stayed at 40. Both observations held in all 20 trials.
The portable evidence archive includes `policy/ipc-priority.csv`. This
two-thread probe leaves the public-channel, pulse and multi-server cases open.

## Service-failure matrix

All six cases passed on the secure QNX target using the same runtime build
as the latest Act 1 pass. Each was run once on the empty course.

| Case | Brake command | Deceleration | Standstill |
|---|---:|---:|---:|
| Bridge termination | 12.61 ms | 147.17 ms | 1.857 s |
| Bridge hang | 443.28 ms | 578.55 ms | 2.289 s |
| Bridge termination and recovery | 34.44 ms | 168.87 ms | 1.879 s |
| Supervisor termination | 6.55 ms | 142.63 ms | 1.859 s |
| Supervisor hang | 186.28 ms | 322.35 ms | 2.032 s |
| Controller termination | 9.52 ms | 114.86 ms | 1.581 s |

The recovery case verified a fresh bridge PID, new proposal approval and
resumed motion after approval. The report identifies the six recording
directories and their verdicts:
[recovery-matrix-20261204T075606_302276Z.json](../results/evidence/recovery-matrix-20261204T075606_302276Z.json).

The combined crosswalk and bridge-hang retry also passed. An avoidable
pedestrian entered the braking corridor 44.56 ms before the recorded bridge
suspension. The supervisor recorded its envelope stop 22.00 ms after
suspension, and the plant recorded the brake command 8.91 ms later. The
shuttle stopped without contact. This was one overlapping event. The original
R5 campaign calls for repeated entries after suspension. The first attempt
remains invalid because it suspended the bridge after braking had begun.
Evidence: [20261204T080032_511868Z_crosswalk_bridge_hang_GD/verdicts.json](../results/evidence/20261204T080032_511868Z_crosswalk_bridge_hang_GD/verdicts.json).

## Core acceptance work

The closed-loop validator still checks separation at 10 ms intervals for
the first three seconds and lane containment through standstill. The shared
geometry skips exact overlap projections when the shapes are clearly
separated and evaluates the boundary with the original corner check. The
rollout reuses actor headings. It merges the switch-time branches only when
the old and new commands produce the same straight-line setpoints.

Earlier passing Act 1 pilots on several builds recorded p99 decision latency
from 52.04 to 211.99 ms. These per-run p99 measurements include in-guest
scheduling and IPC. See the separate frozen-build report for the distribution
on a single image and runtime.

| Final isolated rollout case | Median | p99 | Trials |
|---|---:|---:|---:|
| Initial Act 1 proposal | 39.41 ms | 55.21 ms | 50 |
| Repeated straight route | 18.93 ms | 23.15 ms | 50 |
| Slightly angled route | 42.25 ms | 69.30 ms | 50 |
| Slow straight route | 50.21 ms | 65.71 ms | 50 |

The longest-horizon 5 ms p99 gate is unmet in this wall-clock QEMU
configuration. The isolated data is [spikes/rollout-core-suite.csv](../results/evidence/spikes/rollout-core-suite.csv).
A native build of the same sources on this Mac measured p99 from 0.44 ms
to 1.88 ms across those cases. This is a host measurement.
Evidence: [spikes/rollout-core-host-native.csv](../results/evidence/spikes/rollout-core-host-native.csv).

The maneuver suite rejected 40 of 40 scripted unsafe proposals in each of
three runs. Each controller receive log contains only the single permitted
hold command. The rules were V5 speed/range (11), V9 road (24), and V10
heading (5), per run. The frozen suite covers the defensive maneuver cases
and scripted variants. The original protocol and adversarial comparison
campaigns remain open.

The secure scheduling probe repeated the configured priority boundary 20
times for each of the five roles. Observed ceilings were AI 63, observer 70,
supervisor 85, controller 90, and plant 200. Every request one priority above
each ceiling returned EPERM. Raw evidence is
[spikes/demo-policy/priority-boundaries.txt](../results/evidence/spikes/demo-policy/priority-boundaries.txt).

The QNX motion-kernel probe passed T1, T2 and T3 against an independent
Python reference. Straight, steering and braking position errors were
0.041 cm, 2.21 cm and 1.76 cm. The probe integrated 5 ms releases in the
guest. The reference ran independently on the host. This comparison covers
the numerical kernel. Run-time release jitter is measured in the mission
recordings. Evidence: [spikes/dynamics-target.json](../results/evidence/spikes/dynamics-target.json).

The wall-clock repeatability report is
[release-gate-20261204T081721_062954Z.json](../results/evidence/release-gate-20261204T081721_062954Z.json). It records each attempt,
the runtime hashes and each consecutive-pass count. The run was stopped
after wall-clock timing invalidated one Act 1 run (1.21% plant overruns)
and one bridge-recovery run (2.95%).

The separate instruction-counted QEMU pilot is
[release-gate-20261204T082633_190296Z.json](../results/evidence/release-gate-20261204T082633_190296Z.json). Act 1 stayed in
SAFE_STOP after stale proposals and heartbeat delays. The bridge-hang run
was invalid for missed plant releases and for injecting the fault after the
shuttle had stopped. This condition does not establish a passing streak.

## Independent heartbeat build

The rebuilt immutable policy allows the supervisor to attach its dedicated
heartbeat channel. The existing process-type connection graph still applies.
The receiver checks the kernel sender PID against the registered bridge.
The command path rejects an approval if validation runs beyond the dispatch
deadline or the operating mode changes during validation.

The first Act 1 run of this build passed at 120.99 m with 0.172% plant overruns
and 55.71 ms p99 decision latency. Across 2,999 connected heartbeat samples,
the oldest sample was 134.28 ms and the supervisor recorded no heartbeat
timeout. The separate bridge-hang run passed and recorded braking at 493.23 ms.
The bridge-recovery run passed with a new PID and fresh approval before motion.
Evidence: [spikes/runtime-ipc-heartbeat.json](../results/evidence/spikes/runtime-ipc-heartbeat.json),
[20261204T083229_392084Z_act1_overtake_GD/verdicts.json](../results/evidence/20261204T083229_392084Z_act1_overtake_GD/verdicts.json),
[20261204T083722_495278Z_empty_GD/verdicts.json](../results/evidence/20261204T083722_495278Z_empty_GD/verdicts.json) and
[20261204T083445_635755Z_empty_GD/verdicts.json](../results/evidence/20261204T083445_635755Z_empty_GD/verdicts.json).

All six service-failure cases have one passing recording on this build. The
selected recordings are indexed in [recovery-matrix-heartbeat-selected.json](../results/evidence/recovery-matrix-heartbeat-selected.json).
The two source reports record all attempts, including captures rejected for
plant overruns:
[recovery-matrix-20261204T083342_401598Z.json](../results/evidence/recovery-matrix-20261204T083342_401598Z.json) and
[recovery-matrix-20261204T083722_493274Z.json](../results/evidence/recovery-matrix-20261204T083722_493274Z.json).

The crosswalk and maneuver suite also passed on the rebuilt image. The
crosswalk entered reduced mode and cleared the exit. The maneuver suite
rejected all 40 unsafe proposals and the controller received one hold command.
Evidence: [20261204T084024_761964Z_crosswalk_approach_GD/verdicts.json](../results/evidence/20261204T084024_761964Z_crosswalk_approach_GD/verdicts.json) and
[20261204T084113_409973Z_maneuver_validation_GD/verdicts.json](../results/evidence/20261204T084113_409973Z_maneuver_validation_GD/verdicts.json).

## December 6 follow-up

Straight-line numerical integration skips steering work when yaw, steering,
and commanded steering are exactly zero. The general pursuit calculation
derives the same steering angle from the lateral projection of the aim vector.
The host tests include 169 comparisons against an independent geometric
reference. The supervisor now also checks whether a moving pedestrian's
projected path can enter the braking corridor during the 350 ms response
window. The stationary-pedestrian rule still uses the existing disk test.

The isolated QNX benchmark used 50 samples per case before and after the
changes. Each number is a per-case p99 in milliseconds.

| Case | Before | Current |
|---|---:|---:|
| Initial Act 1 proposal | 56.78 | 63.60 |
| Repeated straight route | 22.64 | 17.74 |
| Slightly angled route | 61.43 | 58.29 |
| Slow straight route | 87.01 | 45.83 |

The 5 ms target remains unmet. The initial proposal's p99 increased in this
sample while the other three decreased. All benchmark proposals were accepted.
Evidence is in [spikes/rollout-dec6-baseline.csv](../results/evidence/spikes/rollout-dec6-baseline.csv) and
[spikes/rollout-dec6-final.csv](../results/evidence/spikes/rollout-dec6-final.csv).

The four invalid attempts from the previous 20-run batch had maximum gaps
of 83.7, 517.0, 189.5, and 254.2 ms between plant releases on a 5 ms schedule.
These gaps establish the scale of the missed deadlines. They do not isolate
which host or guest component caused the stall.

On the original 90 m crossing, the guest scheduled suspension at plant tick
4560. The predictive-supervisor build passed two of three trials and one
was invalid for plant overruns. Neither passing trial recorded pedestrian
contact. Ground-truth corridor entry came 172.67–174.78 ms after suspension,
after the plant had already received a brake command. The guest-timed fault
helper differs from the host-triggered pilots, so these are follow-up checks
under controlled timing. The earlier contact recordings remain in the evidence.
See [crosswalk-repeats-20261205T190412_902082Z.json](../results/evidence/crosswalk-repeats-20261205T190412_902082Z.json).

The current maneuver validation again passed with all 40 unsafe proposals
rejected and only the permitted hold reaching the controller. The ordinary
crosswalk passed on the retry after the first capture exceeded the plant
overrun limit. See [20261205T190719_174081Z_maneuver_validation_GD/verdicts.json](../results/evidence/20261205T190719_174081Z_maneuver_validation_GD/verdicts.json),
[20261205T190632_265762Z_crosswalk_approach_GD/verdicts.json](../results/evidence/20261205T190632_265762Z_crosswalk_approach_GD/verdicts.json) and
[20261205T191422_877491Z_crosswalk_approach_GD/verdicts.json](../results/evidence/20261205T191422_877491Z_crosswalk_approach_GD/verdicts.json).

The rebuilt Act 1 diagnostic batch recorded two consecutive passes, followed
by an invalid run with 4.90% plant overruns and an 842 ms release gap.
The shuttle completed the route in each of those three attempts. The batch
was stopped once 20/20 was no longer attainable within the 20-attempt budget.
This short diagnostic does not replace the previous 16/20 frozen result.
See [release-gate-20261205T190758_882538Z.json](../results/evidence/release-gate-20261205T190758_882538Z.json) for the completed
attempts. The subsequent interrupted recording is retained separately.

The rebuilt bridge-recovery attempt showed standstill, a fresh bridge PID
and new approval before motion resumed. It was invalid because plant
overruns reached 8.74%, with a 631 ms release gap. It does not count toward
the recovery acceptance evidence. See [20261205T191332_122603Z_empty_GD/verdicts.json](../results/evidence/20261205T191332_122603Z_empty_GD/verdicts.json).

## Hardened road supervisor

The running QNX build now includes trusted traffic lights, school zones,
school-bus stop arms, collision acknowledgement, and timed quarantine.
The enlarged scripted driving campaign and timing measurements are in the
[QNX phase report](qnx-phase-report.md). The release dashboard and earlier
recordings still represent their original builds.

Across the frozen driving campaign, 23 of 24 attempts passed. One was
timing-invalid. All six separate lifecycle tests passed. The 5 ms rollout
gate remains unmet, and the offensive suite and bypass knockouts remain
unexecuted. The separate virtual-clock diagnostic failed its driving mission.

## Public submission checkout

The public evidence directory contains the driving campaign index, recovery matrices, rollout timing CSVs, and cited run records. A single fresh secure Act 1 attempt completed the mission with zero recorded property violations. The 1.401% plant overrun rate made the attempt invalid. The guest was stopped after collection. Live attack-suite evidence, an exhaustion measurement and both knockout verdicts remain open. [Verdict](../results/evidence/20261211T123350_207942Z_act1_overtake_GD/verdicts.json) · [Public evidence](../results/evidence/README.md)
