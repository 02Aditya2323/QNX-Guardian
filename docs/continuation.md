# Continuation record

Started 2026-12-04 from Claude's prototype and the v5.1 blueprint. The user
authorized implementation and target testing without per-piece approvals.
The frozen blueprint is retained; deviations and measurements are appended
to decisions/claims rather than rewriting the original expectations.

## Inherited state

- QNX SDP: OrbStack machine `qnx`, `/home/aditya4/qnx800` (existing licence).
- Image builder: `/home/aditya4/qnx-image`; guest disk/IFS: local `image/`.
- QEMU: TCG, aarch64, one CPU, 1 GiB. HVF previously asserted.
- Guest SSH: `scripts/qemu/ssh_target.sh`, localhost:2222.
- Image is **open policy generation**, not secure enforcement.
- No prior git repository; baseline preserved as commit `9b4007f`.
- Last inherited run is not evidence of completion: it ended at x=212.87 m
  and its oracle omitted contact checks, mode caps and integrity checks.
- `host/audit/` referenced in the blueprint was empty; those historical
  host-audit claims cannot be reproduced from the inherited files.

## Work order

1. Repair dynamics/control, perception, disconnect/recovery, bounded IPC and
   evidence recording; meaningful host tests and independent reference model.
2. Verify IPC, priorities, policy and trace on the target; retain raw outputs.
3. End-to-end L0 scenarios, strict manifests/oracle, live/replay dashboard.
4. R1/R2/R3/R5 campaigns and causal knockouts; report failed/invalid runs.
5. Reliability gates, claims ledger, judge's guide and submission materials.

Storage constraint: reuse installed tools; no SDK downloads or VM copies.
Prefer compact raw evidence and one reusable image build tree.
