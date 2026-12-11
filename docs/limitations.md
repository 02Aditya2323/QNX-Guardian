# Limits of the demonstration

This is a simulated low-speed shuttle, not a vehicle or an autonomous-driving
stack. There is no perception, localization, sensor fusion, tire/friction
model or CAN bus. The kinematic bicycle model and scripted actors are modelling
assumptions. The envelope is inspired by stopping-distance approaches; it is
not an implementation of RSS. No safety certification or regulatory compliance
is claimed.

Compromise means arbitrary code running under the AI process identity in the
isolated guest. It is not a demonstrated LLM exploit. Every current maneuver is
L0 scripted. A compromised kernel, supervisor, controller, plant, image or
recording TCB is outside the threat model. CG is a flat-root deployment of the
same applications, not a representation of conventional cars or ECUs.

QEMU runs with TCG on one emulated CPU on an Apple M1 MacBook Air. Enforcement
outcomes and priority ordering are meaningful observations; absolute latency
and release lateness are specific to this environment. They are not hardware
real-time guarantees. Invalid runs remain in the evidence inventory.

The independent oracle uses its own Python geometry and ground truth. It
checks sampled plant steps, not continuous trajectories. Its contact
classification distinguishes avoidable and unavoidable corridor entries, and
its brake-command, deceleration and stop times are separate. Zero observed
breaches do not establish that the system is unbypassable.

The supervisor's predictive pedestrian check projects the delayed actor
position along its recorded heading at constant velocity for 350 ms. It uses
a conservative enlarged rectangle for that sweep. A future turn or speed
change is outside this prediction. The oracle still measures actual entry
and contact using the recorded ground-truth trajectory.

The oracle presently applies actual-speed mode caps strictly. A cap transition
can expose a real braking transient; such a transient is not silently waived.
The numerical substep deviation and failed rate candidates are documented in
`decisions.md`. Historical host-audit evidence referenced by the master context
was absent from the handoff and is not used to support new claims.

An instruction-counted QEMU timing condition may be used for controlled guest
scheduling tests. Its guest virtual clock can differ from host time and is not
cycle accurate. Results from that condition must say so explicitly and must
not be presented as wall-clock latencies, hardware timing or WCET. Manifests
record `-icount` and all other QEMU arguments, and comparison runs use the same
condition. The earlier wall-clock diagnostics are retained separately.
