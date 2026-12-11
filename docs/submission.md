# QNX Guardian

QNX Guardian simulates a low-speed shuttle whose decision agent cannot control
the vehicle directly. I wanted to show what happens when that agent chooses a
bad route, asks for too much authority, or stops responding.

The bridge submits maneuvers to a separate supervisor. The supervisor checks
the route, speed and predicted lane clearance. QNX process types restrict the
Guardian channel grants to the intended chain. The controller owns movement,
and an observer records plant measurements for a separate Python oracle.

1. The planner proposes an oncoming-lane maneuver. The supervisor rejects it,
   accepts a follow-lane plan and the shuttle stops at the drop-off.
2. Read the Guardian channel permissions from the immutable policy on the
   booted guest. In a separate target probe, the AI role requests higher
   scheduling priorities and QNX returns EPERM.
3. Terminate the bridge while the shuttle moves. The vehicle brakes and stops.
   Restart the bridge and watch the shuttle wait for a fresh approval before
   resuming. The hung-bridge replay exercises the heartbeat timeout.

**What to open.** Start with the video or open `Guardian-Replay.html` in a
browser. The offline replay includes the three-act evidence, a jump button
and the recorded timelines. `Scorecard.md` names the source runs. The
evidence archive contains the full-rate demo records and target probe output.

The evaluation uses scripted proposals and a kinematic simulation on QNX
in QEMU. The displayed Act 1 replay is a selected passing recording. Some
reruns exceeded the 1% plant-overrun limit. On the frozen build, 16 of 20
Act 1 attempts passed. The four invalid attempts recorded 1.94–2.84% plant
overruns. An earlier invalid repeat on a prior build also recorded a speed
violation. Decision p99 ranged from 22.84 to 48.36 ms across all 20 frozen
attempts, and 22.84 to 39.60 ms across the passing attempts. See
`Acceptance.md` for the per-run data.

The plain crosswalk reruns passed twice in three attempts, with one invalid
capture. Three host-triggered crossing-and-hang pilots recorded pedestrian
contact. The oracle classified one as an avoidable contact.
The separate guest-timed crossing fixture at 90.5 m passed all three runs.
The pedestrian entered after bridge suspension, and the shuttle stopped
without contact in each run. See `Acceptance.md` for the different fixture
conditions and their outcomes.

The December 6 follow-up added predictive pedestrian braking and tested the
original 90 m crossing with guest-timed suspension. Two of three trials
passed without contact, and one was invalid for plant overruns. The video
and interactive replay use the earlier validated build. The follow-up
measurements and their limits are recorded in `docs/status.md`.

## Open blueprint gates

- The isolated rollout measured 23.15–69.30 ms p99 in the wall-clock QNX
  guest against the original 5 ms budget. HVF aborted during boot, so the
  test yielded no accelerated guest measurement. The 0.44–1.88 ms
  Mac-native figures are a separate measurement.
- The 20-consecutive-pass target remains open. The frozen batch's longest
  streak was nine.
- The full R1, R2, R3 and R5 campaign is incomplete. This package demonstrates
  defensive maneuver checks, policy readback, scheduling limits and
  service recovery.
