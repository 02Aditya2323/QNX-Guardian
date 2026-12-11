# How to verify QNX Guardian

1. Read the claims ledger and choose a recorded run with the outcome you want to inspect. The archived prototype runs are useful for diagnosing failures.
2. Open the run directory. Inspect `manifest.json` for the QEMU clock condition, configuration, artifact hashes and process IDs. Check `verdicts.json` for integrity failures before using the run to support a claim.
3. Open the local dashboard, choose Replay, load the run and scrub through the decision. The green trail follows plant data and the dashed path represents the AI proposal. `planner.jsonl` gives the proposal and the supervisor's reply.
4. Recompute a verdict with `.venv/bin/python host/oracle/oracle.py <run-folder> --pretty`. Verify the artifact hashes with `.venv/bin/python scripts/check_manifest.py <run-folder>`.

In the portable evidence archive, `policy/priority-boundaries.txt` contains
20 scheduling sweeps for each of the five QNX roles. Compare the request at
the role's ceiling with the request one priority above it.

For the maneuver suite, look at `verdicts.rechecked.json` in each
`maneuver_validation_GD` recording. It lists the 40 rejected maneuvers by
rule and checks that only one permitted hold command reached the controller.

The isolated rollout timings are in `rollout-timings.csv`. They measure the
rollout function on the wall-clock QNX guest. The release-gate report identifies
its clock mode and keeps invalid trials visible. See `claims.md` for the
scope of each result.
