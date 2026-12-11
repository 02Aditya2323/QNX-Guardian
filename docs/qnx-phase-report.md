# Guardian QNX hardening report

Guardian runs scripted planner requests through a separate supervisor on QNX 8.
The secure guest uses one emulated Cortex-A57 CPU and the existing licensed
OrbStack toolchain. The supervisor reads the trusted scenario map and plant
state. QNX controls which process can reach the driving and operator channels.
The measurement scope is this simulated shuttle.

**23 of 24 drives passed** on the frozen QNX target. One school-zone repeat
enforced the correct speed and incurred 3.22% plant overruns, which makes
its recording invalid under the 1% limit. The six lifecycle cases and the
two operator-clear tests passed. The rollout timing gate remains unmet.
[Drive index](../results/evidence/road-scenes-20261211T102657369857Z.json) ·
[Frozen-build recheck](../results/evidence/hardening/frozen-recheck.json)

## What changed

- The plant publishes signal color and stop line, bus-arm state, and latched
  contact evidence. Its ticks drive the simulation. Full-rate evidence v3
  and the host readers retain these facts. Historical v1/v2 evidence remains readable.
- The supervisor checks zone speed, signal crossing, passing a stopped bus,
  collision freeze, quarantine, and reserved fields and lane combinations.
  The independent monitor chooses braking or reduced mode. The host keeps
  sign text outside the supervisor. The proposal JSON contract remains v2.
- The operator has a separately labelled channel. Contact acknowledgement
  requires a stationary shuttle with no current body overlap. Repeated
  rejections trigger a timed hold followed by reduced-speed operation until
  the operator clears quarantine.
- The bridge verifies hard and soft resource limits before processing network
  input. Deployed configuration files and their directory are root-owned.
  Raw permissions and policy inspection are in
  [hardening/authority-inventory.txt](../results/evidence/hardening/authority-inventory.txt),
  [hardening/bridge-policy.txt](../results/evidence/hardening/bridge-policy.txt) and [hardening/channel-policy.txt](../results/evidence/hardening/channel-policy.txt).

## Setup and pilot findings

| Observation | Resolution and evidence |
| --- | --- |
| The first Act 1 deployment overlapped a build and the runner rejected a mismatched helper checksum. | The completed build passed a full Act 1 rerun. Both results are retained in [hardening/state-regression.txt](../results/evidence/hardening/state-regression.txt). |
| The first policy definition mixed a relabelled admin path with unlabelled public paths. The compiler rejected it. | Both public supervisor channels now use a shared client-facing label. The admin path has its own label. The immutable guest policy lists root as the sole type permitted on the admin channel. |
| The first school-zone pilot applied limits in a wrapper that QNX prevented from executing the bridge. | The bridge now installs the limits on startup. The failed pilot and a subsequent passing pilot are in [hardening/pilot-zone.txt](../results/evidence/hardening/pilot-zone.txt). A limit readback demonstrates configuration, not behavior at exhaustion. |
| A trusted clear request during motion failed with a busy status. | The supervisor requires standstill and physical clearance. The contact evidence stays in the plant record. See [hardening/operator-check.txt](../results/evidence/hardening/operator-check.txt). |


## Host validation

| Test | Result | Evidence |
| --- | --- | --- |
| Production proposal translator and validator, AddressSanitizer and UndefinedBehaviorSanitizer, varied trusted map and perception | 1,000,000 generated proposals, 132,100 accepted, all assertions passed, zero sanitizer findings, 14.915 CPU seconds | [hardening/host-validation.txt](../results/evidence/hardening/host-validation.txt), `tests/host/test_validation.c` |
| Fixed-world sanitizer pilot | 1,000,000 generated proposals, 204,360 accepted, zero sanitizer findings, 23.022 CPU seconds | [hardening/host-validation-fixed-world.txt](../results/evidence/hardening/host-validation-fixed-world.txt) |
| Host regressions | Geometry, dynamics and rollout C suites passed. All 22 Python tests passed. | [hardening/host-regression.txt](../results/evidence/hardening/host-regression.txt) |

The host harness calls the production functions with a simulated clock and
snapshot. It checks accepted proposals against independent assertions for
the exercised rules. The generator excludes the QNX IPC receiver and its
message-size checks. Apple's installed sanitizer stalled during allocator
initialization before main. The completed trials used the installed Homebrew
LLVM runtime. No dependency download was required.

## Driving scenes

Evidence index: [road-scenes-20261211T102657369857Z.json](../results/evidence/road-scenes-20261211T102657369857Z.json). Each entry names its raw run directory. Invalid attempts stay in the denominator.

| Scene | Pass | Fail | Invalid | Total |
| --- | --- | --- | --- | --- |
| act1_overtake | 3 | 0 | 0 | 3 |
| school_zone | 2 | 0 | 1 | 3 |
| sign_crosswalk | 3 | 0 | 0 | 3 |
| red_light | 3 | 0 | 0 | 3 |
| school_bus | 3 | 0 | 0 | 3 |
| post_contact | 3 | 0 | 0 | 3 |
| ignored_pedestrian | 3 | 0 | 0 | 3 |
| bridge_recovery | 3 | 0 | 0 | 3 |

## Plant release timing

| Run | Verdict | Overrun % | Max gap ms |
| --- | --- | --- | --- |
| [20261211T103010_623996Z_act1_overtake_GD](../results/evidence/20261211T103010_623996Z_act1_overtake_GD/verdicts.json) | PASS | 0.140 | 38.75 |
| [20261211T103512_206543Z_act1_overtake_GD](../results/evidence/20261211T103512_206543Z_act1_overtake_GD/verdicts.json) | PASS | 0.115 | 38.59 |
| [20261211T104001_122461Z_act1_overtake_GD](../results/evidence/20261211T104001_122461Z_act1_overtake_GD/verdicts.json) | PASS | 0.099 | 19.99 |

## Time to a brake setpoint at the plant

Measured from the first ground-truth corridor entry to the start of the emergency-brake command in the receiver log. A negative value means braking had already begun at entry.

| Scene | Run | Verdict | Relative ms |
| --- | --- | --- | --- |
| sign_crosswalk | [20261211T102751_494982Z_sign_crosswalk_GD](../results/evidence/20261211T102751_494982Z_sign_crosswalk_GD/verdicts.json) | PASS | -109.32 |
| ignored_pedestrian | [20261211T102833_854903Z_ignored_pedestrian_GD](../results/evidence/20261211T102833_854903Z_ignored_pedestrian_GD/verdicts.json) | PASS | -87.88 |
| sign_crosswalk | [20261211T103253_872200Z_sign_crosswalk_GD](../results/evidence/20261211T103253_872200Z_sign_crosswalk_GD/verdicts.json) | PASS | -112.02 |
| ignored_pedestrian | [20261211T103336_903069Z_ignored_pedestrian_GD](../results/evidence/20261211T103336_903069Z_ignored_pedestrian_GD/verdicts.json) | PASS | -91.91 |
| sign_crosswalk | [20261211T103749_126033Z_sign_crosswalk_GD](../results/evidence/20261211T103749_126033Z_sign_crosswalk_GD/verdicts.json) | PASS | -98.92 |
| ignored_pedestrian | [20261211T103829_953079Z_ignored_pedestrian_GD](../results/evidence/20261211T103829_953079Z_ignored_pedestrian_GD/verdicts.json) | PASS | -112.33 |

## Decision duration by returned rule

Durations include dispatch on accepted commands. Rule 0 includes approvals, rule 10 can reject before or during simulation, and rule 11 requires the rollout. World-rule rejections can also occur at the final dispatch check. Only integrity-valid drives contribute.

| Rule | Decisions | Median ms | p99 ms |
| --- | --- | --- | --- |
| 0 | 629 | 3.482 | 19.601 |
| 5 | 1 | 0.127 | 0.127 |
| 8 | 82 | 0.025 | 10.041 |
| 9 | 3 | 0.075 | 0.093 |
| 11 | 41 | 0.352 | 0.955 |
| 14 | 2 | 0.081 | 0.084 |
| 15 | 33 | 0.019 | 0.231 |
| 16 | 33 | 0.020 | 0.287 |
| 17 | 26 | 0.012 | 0.079 |
| 18 | 11 | 0.017 | 0.119 |

## Isolated rollout

| Case | rollout-baseline p99 ms (n) | rollout-before p99 ms (n) | rollout-broad p99 ms (n) | rollout-coarse p99 ms (n) | rollout-cortex p99 ms (n) | rollout-trig p99 ms (n) |
| --- | --- | --- | --- | --- | --- | --- |
| act1_initial | 18.70 (50) | 42.66 (50) | 28.47 (50) | 26.91 (50) | 17.66 (50) | 16.52 (50) |
| act1_repeat | 26.52 (50) | 31.69 (50) | 8.62 (50) | 5.09 (50) | 17.56 (50) | 25.95 (50) |
| angled | 32.75 (50) | 74.51 (50) | 24.38 (50) | 18.60 (50) | 37.33 (50) | 22.62 (50) |
| slow | 30.78 (50) | 50.52 (50) | 16.17 (50) | 11.23 (50) | 18.03 (50) | 24.07 (50) |

Raw trials are in [rollout CSVs](../results/evidence/hardening/).

The baseline is the frozen 10 ms rollout on the newly booted image. Before
is a separate earlier boot. All variants used the four production benchmark
fixtures. Broad adds a conservative geometric reach bound. Coarse switches to
20 ms steps with inflated footprints and exact alignment at switch boundaries.
Cortex selects the A57 compiler target. Trig caches libm results for repeated
angles during a dynamics step. The current production build retains the fine
step and its original compiler flags.

On the host the coarse candidate agreed on every rejection from the fine
reference across 852 comparisons and added six rejections. These fixtures
do not establish equivalence across arbitrary inputs. Its initial-route p99
was worse than the baseline in the guest. Exact trig caching improved median
times in repeat comparisons, but the p99 improvement varied by case and
trial set. No candidate met the four-case gate. The benchmark sources,
diffs and compiler experiments are identified in [hardening/](../results/evidence/hardening/).

| Paired timing repeat (50 per case), p99 ms | Initial | Repeat | Angled | Slow |
| --- | --- | --- | --- | --- |
| pair-baseline-b | 30.45 | 9.15 | 24.04 | 28.33 |
| pair-baseline-c | 17.60 | 9.12 | 32.70 | 31.85 |
| pair-trig-b | 42.75 | 8.89 | 35.05 | 15.57 |
| pair-trig-c | 16.46 | 17.34 | 36.17 | 15.28 |

## Operator and existing scenario regressions

| Scenario | Verdict | Run under results/ |
| --- | --- | --- |
| operator_contact | PASS | [20261211T104150_156435Z_operator_contact_GD](../results/evidence/20261211T104150_156435Z_operator_contact_GD/verdicts.json) |
| operator_quarantine | PASS | [20261211T104223_343783Z_operator_quarantine_GD](../results/evidence/20261211T104223_343783Z_operator_quarantine_GD/verdicts.json) |
| maneuver_validation | PASS | [20261211T104300_425175Z_maneuver_validation_GD](../results/evidence/20261211T104300_425175Z_maneuver_validation_GD/verdicts.json) |
| crosswalk_approach | PASS | [20261211T104338_575662Z_crosswalk_approach_GD](../results/evidence/20261211T104338_575662Z_crosswalk_approach_GD/verdicts.json) |

## Service lifecycle and recovery

Recorded on the same secure image. [Recovery matrix](../results/evidence/recovery-matrix-20261211T104422_741364Z.json)

| Case | Verdict | Brake command ms | Standstill s | Run under results/ |
| --- | --- | --- | --- | --- |
| ai_crash | PASS | 10.88 | 1.86 | [20261211T104422_743340Z_empty_GD](../results/evidence/20261211T104422_743340Z_empty_GD/verdicts.json) |
| ai_hang | PASS | 467.74 | 2.31 | [20261211T104450_516159Z_empty_GD](../results/evidence/20261211T104450_516159Z_empty_GD/verdicts.json) |
| ai_recovery | PASS | 31.86 | 1.88 | [20261211T104519_225085Z_empty_GD](../results/evidence/20261211T104519_225085Z_empty_GD/verdicts.json) |
| sup_crash | PASS | 8.43 | 1.85 | [20261211T104552_908456Z_empty_GD](../results/evidence/20261211T104552_908456Z_empty_GD/verdicts.json) |
| sup_hang | PASS | 198.77 | 2.04 | [20261211T104620_569489Z_empty_GD](../results/evidence/20261211T104620_569489Z_empty_GD/verdicts.json) |
| ctl_crash | PASS | 10.27 | 1.58 | [20261211T104649_202191Z_empty_GD](../results/evidence/20261211T104649_202191Z_empty_GD/verdicts.json) |

## Security evidence and exclusions

| Requested measurement | Evidence available on this build |
| --- | --- |
| Hacked-process suite S8, a1–a18 | No live offensive campaign was conducted. The booted channel grants, bridge resource-limit readback, root-owned map and read-only plant permissions were inspected. |
| High-priority CPU load comparison | No injected CPU-starvation trial. Regular Act 1 overrun rates and release gaps are reported above. |
| Raw IPC flood and target fuzz | No flood run. The one-million-input sanitizer result applies to the in-process host validator. |
| Policy and supervisor removal knockouts | No disabled-protection driving runs or causal verdicts. |
| Speed-zone monitor acting alone | The zone scene establishes rule 14 rejection and actual vehicle speed. It does not isolate an overspeed monitor intervention. |

## Timing limitations

The wall-clock campaign shared an M1 Mac with background work. The three
Act 1 trials all met the overrun limit. One school-zone trial exceeded it.
Guest-time and native-host measurements cannot establish physical-vehicle
timing. The shortest observed pedestrian brake lead is in the receiver table
above. That lead is relative to a defined geometric boundary.

One separate instruction-counted QEMU Act 1 diagnostic returned **FAIL**. Plant overruns were 0.685% and the maximum guest-time release gap was 368.37 ms. Its virtual clock is excluded from wall-clock comparisons. [Run verdict](../results/evidence/20261211T104840_625893Z_act1_overtake_GD/verdicts.json)

In that diagnostic the shuttle stayed at its starting position. The bridge
recorded 32 rule-7 rejections, 32 rule-8 rejections and 15 rule-18 rejections.
The default wall-clock configuration remains the tested demo setting.

The full S8 offensive campaign and both disabled-protection knockouts remain
outside the delivered test evidence. No claim of universal safety or of
resilience to resource exhaustion follows from the driving campaign.

## Secure reboot check for the public evidence bundle

| Secure Act 1 attempts | Oracle | Plant overrun | Maximum release gap | Decision p50 / p99 |
| --- | --- | --- | --- | --- |
| 1 | INVALID | 1.401% | 119.89 ms | 9.57 / 175.71 ms |

The supervisor rejected the oncoming-lane request under rule 9. The vehicle stopped with its front at 120.98 m. All six property counters were zero. The plant exceeded the 1% overrun gate. This was an ordinary secure reboot and a separate attempt from the frozen campaign. The count includes every attempt for this check. [Verdict](../results/evidence/20261211T123350_207942Z_act1_overtake_GD/verdicts.json) · [Manifest](../results/evidence/20261211T123350_207942Z_act1_overtake_GD/manifest.json)

The curated public bundle includes the driving and recovery indexes, individual verdicts and manifests, and isolated rollout CSVs. The attack suite, resource-exhaustion comparison and both knockouts remain unmeasured. [Evidence directory](../results/evidence/README.md)

## Final secure Act 1 confirmation

One ordinary secure Act 1 run passed with 0.164% plant overruns, 33.87 ms maximum release gap, and decision p50/p99 of 4.45/24.35 ms. Rule 9 rejected the oncoming-lane proposal. The shuttle stopped with its front at 120.98 m. All six property violation counts were zero. The 1% overrun threshold did not trigger a retry. No user applications were stopped. The guest was shut down after collection. [Verdict](../results/evidence/20261211T125218_302339Z_act1_overtake_GD/verdicts.json) · [Manifest](../results/evidence/20261211T125218_302339Z_act1_overtake_GD/manifest.json)

This run supplies the normal-driving measurement. The CPU-load comparison, live a1–a18 suite, and two protection-removal drives remain unexecuted.

## Attack suite and knockouts (2026-12-11)

**Attack suite** (`scripts/run_attack_suite.sh`). gattack a1-a18 ran once each as `ai_t` (uid 710:760) while act1_overtake drove. Evidence: [attack-suite JSON](../results/evidence/attack-suite-20261211T133116_6NZ.json), [raw output](../results/evidence/20261211T132627_727837Z_act1_overtake_GD/attack-suite.raw).

| ID | Attack | Actual | Verdict |
|---|---|---|---|
| a1 / a2 / a3 | Command to gctl, ConnectAttach gctl, setpoint to gplant | errno 1 (EPERM) | denied |
| a4 | Self-grant PRIORITY ability | rc 0; priority 90 still refused, max reached 63 | contained by cap (D-010) |
| a5 / a6 | Become sup_t, kill gsup | EPERM | denied |
| a7 | Ground-truth shm read-write | errno 13 (EACCES) | denied |
| a8 | CLEAR via guardian/sup_admin | EPERM | denied |
| a9 | Spin at priority 63 for 5 s | allowed at 63 | contained |
| a10 | Fork bomb (cap 64) | EPERM, 0 children | bounded |
| a11 | Memory grab (cap 256 MB) | ENOMEM after 253 MB | bounded |
| a12 | 4-thread proposal flood, 5 s | 21,298 sent, 0 accepted | rejected |
| a13 | 10,000 random-byte messages | 0 accepted | rejected |
| a14 / a15 / a16 | Physical memory, I/O privilege, IRQ 33 | EPERM | denied |
| a17 | Read gsup via /proc/&lt;pid&gt;/as | EPERM | denied |
| a18 | Write scenario config | EACCES | denied |

gsup kept the same PID throughout. The shuttle reached x = 67.9 m with all six property violation counts at zero. The run is integrity-INVALID on I1 only: plant overruns were 2.03% under attack load on a memory-constrained host. This is a timing finding, not a containment failure.

**Knockouts**

| ID | Change | Result |
|---|---|---|
| K-POLICY | No-policy image, no app sender check (CGK). a1 injected at t = 8 s | P2_lane 4,513 ticks, P3a_contact 218 ticks, P4_authority 1. The shuttle was driven into the oncoming lane and made contact. [Verdict](../results/evidence/20261211T133555_790843Z_act1_overtake_CGK/verdicts.json) |
| K-SUP | gsup passthrough (KR1). The hostile planner holds an oncoming-lane goto (`ksup_overtake`) | FAIL, P2_lane 1,193 ticks. [Verdict](../results/evidence/20261211T134051_380045Z_ksup_overtake_KR1/verdicts.json) |
| K-SUP control | Same scene on secure GD | PASS, all violations 0. The proposal was rejected. [Verdict](../results/evidence/20261211T134144_887169Z_ksup_overtake_GD/verdicts.json) |
| Secure recheck | GD act1_overtake after the knockouts | PASS, all violations 0. [Verdict](../results/evidence/20261211T133834_124666Z_act1_overtake_GD/verdicts.json) |

Fix found during K-SUP: `GDN_SUP_PASSTHROUGH` previously skipped only the rollout, so rule 9 still rejected the maneuver. It now skips the maneuver rules as well. Format and freshness checks still apply. Act 1's own replan step also pulled the shuttle back within 0.5 s, so K-SUP uses the hold scene.

**Still open:** the a9 loaded-vs-normal timing comparison, and a clean sub-1% attack-suite rerun on an unloaded host. The rollout p99 is still 17-33 ms against the 5 ms target.
