#!/usr/bin/env python3
"""Manual driver: a person is the planner.

The person's key presses reach gproxy through the console director, exactly
like an LLM's proposals: same port, same identity on the guest (ai_t, uid 710),
same supervisor. This loop only keeps the run alive until the scene ends and
creates planner.jsonl, which the director appends to.
"""
from __future__ import annotations

import time
from pathlib import Path

from host.planner.llm_driver import telemetry


def drive(scenario, log, duration=None):
    end = duration or scenario['duration_s']
    open(log, 'a').close()
    stop = Path(log).parent / 'STOP'
    start = time.monotonic()
    while not stop.exists() and time.monotonic() - start < end + 30:
        try:
            r = telemetry()
        except OSError:
            time.sleep(.2)
            continue
        if r and 'tick' in r and r['tick'] / r.get('plant_hz', 200) >= end:
            return
        time.sleep(.2)
    if stop.exists():
        return
    raise TimeoutError('guest simulation failed to reach requested duration')
