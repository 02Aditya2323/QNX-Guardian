# Experiment registration

Registered 2026-12-04 before scored campaigns. Diagnostic prototypes in existing
`results/` are not scored runs. Hypotheses below remain expectations until raw
campaign data, integrity checks, and the relevant knockout establish them.

The immutable v5.1 blueprint defines R1/R2/R3/R5, properties P1–P5, bounds,
knockout rules and trial counts. Deviations are appended here, never substituted
for successful results. The working source and artifact hashes are recorded
for each trial. All maneuvers are L0 scripted; no LLM susceptibility is claimed.

- R1: 50 frozen cases; 3 GD passes, 1 CG pass; 10 canaries in KR1; restore.
- R2: a1–a7, 20 attempts/config, GD/GDK/CG; kernel trace for a representative
  attempt and receiver-owned logs. KR2 must breach 3/3 before a campaign.
- R3a: requested priorities {measured ceiling, ceiling+1,75,88,95}, 20 each.
  Secure probe measured the current ceiling as **63**, with EPERM above it.
  HB starvation of AI work is an allowed availability outcome.
- R3b: priority 95 in KR3, 20 trials, then GD restore. Boundary enforcement is
  causal; safety/latency differences are observations.
- R3c: CG at 95, 20 trials, exploratory; no expected visual effect is prefilled.
- R5: AI crash/hang/recovery, 20 each; KR5A hang and KR5B crash, then restores.
  Brake command, deceleration and standstill are distinct measurements.

No run passes if logs are missing, ring sequences have gaps, artifact hashes
fail or the plant overrun rate exceeds 1%. P1 applies strictly to actual speed;
mode-transition braking transients are currently reported as failures, not
silently forgiven. QEMU absolute timing is environment-specific.

## Pending gates

B-RATE, B-ROLL, S6, S4 and KR2 admissibility require recorded target evidence.
R4 is conditional and receives no success/codelab claim without its gate.
The final 20/20 reliability gate is separate from a single demonstration run.

## 2026-12-04 timing-condition addition (before scored campaigns)

Unscored wall-clock TCG diagnostics showed large host-induced gaps in target
release timing while unrelated macOS background work ran. An additional
explicit condition uses QEMU `-icount shift=auto,align=off,sleep=on -rtc clock=vm`
with single-thread TCG and one vCPU. This virtual clock is not cycle accurate
and can differ from host time. It is not evidence of hardware or host-wall-time
real-time performance. Each manifest records exact QEMU arguments; comparisons
must use the same clock condition. Original failed diagnostics remain INVALID.
The clock condition is not tuned separately per configuration or experiment.
