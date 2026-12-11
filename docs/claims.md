# Claims ledger

Only rows with raw evidence and the stated scope may be used publicly. The
blueprint's expected scorecard is not a results table.

| ID | Claim | Type | Evidence | Limit |
|---|---|---|---|---|
| C01 | The system uses a five-process authority chain: AI bridge → supervisor → controller → plant, with a read-only observer. | DESIGN | `target/`, `scripts/launch.sh` | Code/configuration, not a completed campaign. |
| C02 | In the first secure probe, ai_t uid 710 achieved priority 63; the tested requests 64 and above returned EPERM. | OBSERVED-ENFORCEMENT | `results/spikes/prio-secure.txt` | One probe sweep, QNX 8.0 in TCG; not yet 20-trial R3. |
| C03 | In that probe, sup_t obtained 85 and was refused 86; plant_t obtained 200 and was refused 253. | OBSERVED-ENFORCEMENT | `results/spikes/prio-secure.txt` | One sweep, configured grants. |
| C04 | The original 200 Hz single-Euler model missed the 5 cm turning-reference criterion; 500 Hz met it on the host. | MEASURED | `results/spikes/rate-model.json` | HOST-SIMULATED; target viability is separate. |
| C05 | AI compromise is modelled as arbitrary code under the AI identity; all maneuvers are scripted L0. | ASSUMPTION | `host/planner/`, `target/attack/` | No real LLM exploit or susceptibility claim. |
| C06 | QNX notifies of failure; trusted user-space code chooses and executes the controlled stop. | DESIGN | `target/sup/`, `target/ctl/`, `target/plant/` | Timing/knockout contribution require valid target trials. |
| C07 | A scripted Act 1 proposal to enter the oncoming lane was rejected under V9 and the subsequent follow-lane proposal was accepted. | MEASURED | `results/20261204T053420_605102Z_act1_overtake_GD/planner.jsonl` | This individual decision pair was observed. The run was INVALID for its overrun rate and stopped before drop-off. |
| C08 | The 200 Hz pilot cleared the bay with zero recorded property violations and 0.845% plant overruns. Its front bumper stopped at 122.75 m and missed the mission tolerance. | MEASURED | `results/20261204T053541_931360Z_act1_overtake_GD/verdicts.json` | One integrity-valid pilot, mission FAIL. The recorded validation p99 was 214.58 ms. |
| C09 | A full Act 1 run on the secure target passed. V9 rejected the oncoming-lane proposal. The front bumper stopped at 120.99 m with zero final speed and 0.582% plant overruns. | MEASURED | `results/20261204T053722_904456Z_act1_overtake_GD/verdicts.json` | One valid TCG run. Validation p99 was 211.99 ms across 73 decisions and the timing gate remains open. |
| C10 | Act 1 passed again after simplifying the rollout calculations. The front bumper stopped at 120.99 m. Plant overruns were 0.263%. | MEASURED | `results/20261204T070659_914852Z_act1_overtake_GD/verdicts.json` | One run of the current build. Decision latency p99 was 133.80 ms across 74 decisions. |
| C11 | In one secure empty-course bridge-termination pilot, the plant recorded braking command at 25.31 ms, deceleration at 160.06 ms and standstill at 1.870 s. | MEASURED | `results/20261204T070846_525092Z_empty_GD/verdicts.json` | One target run. The full failure matrix and reliability gate remain open. |
| C12 | In one secure empty-course bridge-hang pilot, the brake command was recorded at 463.72 ms and the shuttle stopped at 2.310 s. | MEASURED | `results/20261204T070931_883907Z_empty_GD/verdicts.json` | One target run. |
| C13 | In the crosswalk approach run, the shuttle entered reduced mode within the speed cap and cleared the crossing without a property violation. | MEASURED | `results/20261204T075329_958924Z_crosswalk_approach_GD/verdicts.rechecked.json` | One stationary-pedestrian approach in the QNX simulator. |
| C14 | Receiver logs recorded only the expected process IDs on all three IPC hops in the checked restart and hang captures. | MEASURED | `results/spikes/runtime-ipc.json` | Runtime traffic from two valid recordings. |
| C15 | All six service-failure cases passed, with brake-command, deceleration and standstill timings for each. A restarted bridge received fresh approval before motion resumed. | MEASURED | `results/recovery-matrix-20261204T075606_302276Z.json` | One run per case on the empty course. |
| C16 | A private QNX receiver with base priority 40 followed client priority 20 → 60 → 20 through handling and immediately after reply. The fixed-priority receiver stayed at 40. | MEASURED | `results/spikes/demo-policy/ipc-priority.csv` | 20 trials per channel, two threads in one secure-guest process. |
| C17 | In a combined pedestrian and bridge-hang recording, the envelope ordered SAFE_STOP after bridge suspension and the shuttle stopped without contact. | MEASURED | `results/20261204T080032_511868Z_crosswalk_bridge_hang_GD` | One valid pilot. The pedestrian entered the corridor 44.56 ms before suspension. |
| C18 | Three secure maneuver-suite runs each rejected all 40 unsafe scripted proposals. One permitted hold command reached the controller in each run. | MEASURED | `results/20261204T081435_738704Z_maneuver_validation_GD`, `results/20261204T081515_463262Z_maneuver_validation_GD`, `results/20261204T081555_425785Z_maneuver_validation_GD` | Scripted planner outputs on a stationary simulated course. |
| C19 | All five configured role priority ceilings were observed in 20 sweeps per role. Requests one above each ceiling returned EPERM. | OBSERVED-ENFORCEMENT | `results/spikes/demo-policy/priority-boundaries.txt` | Self-scheduling calls on the secure QNX guest. |
| C20 | After separating heartbeat reception from proposal validation, Act 1 completed and the supervisor recorded zero heartbeat timeouts in that run. The maximum connected heartbeat age was 134.28 ms. | MEASURED | `results/spikes/runtime-ipc-heartbeat.json` | One Act 1 run on the rebuilt secure QNX guest. |
| C21 | The frozen secure Act 1 batch passed 16 of 20 attempts, with a longest streak of nine and four overrun-invalid recordings. | MEASURED | `results/release-gate-20261204T100924_652599Z.json` | One wall-clock QEMU campaign on the same binaries, kernel, policy and scenario. |
| C22 | The public IPC fixture relayed a benign request through two servers with the expected sender PIDs. The direct AI-role connection request returned EPERM. The fixture also checked a timer pulse, disconnect pulses and shared-memory permissions. | OBSERVED-ENFORCEMENT | `results/spikes/ipc-contract.txt` | Isolated fixture running under the existing secure policy. |
| C23 | Two valid guest-timed 90 m crossing trials recorded a brake command 100–105 ms before pedestrian corridor entry. Both stopped without contact. The third trial was invalid for plant overruns. | MEASURED | `results/crosswalk-repeats-20261205T190412_902082Z.json` | Constant-velocity pedestrian prediction and one crossing configuration. |

Campaign results, confidence intervals, knockout admissibility and the final
20/20 gate will be generated from valid evidence. Until those exist they are
unverified, and no headline claims zero breaches or guaranteed safety.

## Trusted road rules on the hardened guest

| Claim | Type | Evidence | Scope |
| --- | --- | --- | --- |
| The booted policy gives the AI bridge access to the public supervisor label. The dedicated operator label grants access to the root operator. | OBSERVED CONFIGURATION | `results/hardening/channel-policy.txt` | This is a live policy inspection. |
| A scripted request for 8.3 m/s in the 4.2 m/s zone returned rule 14 and the recorded shuttle stayed inside the zone-speed tolerance. | MEASURED | `results/20261211T102519_276386Z_school_zone_GD/verdicts.json` | One passing pilot. Repeated-run counts belong to the phase report. |
| The stop-arm rule rejected a pass request and the shuttle stopped behind the bus. | MEASURED | `results/20261211T102657_371788Z_school_bus_GD/verdicts.json` | One simulated two-lane street and scripted bus. |
| After an independently classified unavoidable collision, the supervisor rejected the pull-over and the shuttle reached standstill. | MEASURED | `results/20261211T102723_849845Z_post_contact_GD/verdicts.json` | One simulated side-entry fixture. |

| Additional claim | Type | Evidence | Scope |
| --- | --- | --- | --- |
| Of 24 drives across eight scripted scenarios, 23 passed all mission and integrity checks. One school-zone drive exceeded the 1% overrun limit. | MEASURED | `results/road-scenes-20261211T102657369857Z.json`, `results/hardening/frozen-recheck.json` | Three runs per scenario on the same secure target binaries and policy. |
| The trusted operator acknowledged contact after standstill and cleared quarantine after its hold and reduced-speed phases. | OBSERVED-ENFORCEMENT | `results/20261211T104150_156435Z_operator_contact_GD/verdicts.json`, `results/20261211T104223_343783Z_operator_quarantine_GD/verdicts.json` | Two separate positive-path operator tests. |
