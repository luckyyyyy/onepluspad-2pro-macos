# SPDX-License-Identifier: BSD-2-Clause-Patent
"""Synthetic protocol records for the offline validator, not tablet data."""
import json
import sys
from pathlib import Path

out = Path(sys.argv[1])
for mode, cycles, calls in [(2, 20, 41), (3, 20, 81), (4, 1, 11), (5, 20, 201)]:
    record = dict(
        Mode=mode, passed=True, stage=5, error=0, hyperError=0, rmError=0,
        api="0x8001", host=1, outstanding=0, retained=0,
        submitted=calls, completed=calls, polled=calls, cycles=cycles,
        empty=0, notifications=0, stale=0, checked=cycles, lent=cycles,
        reclaimed=cycles, matched=cycles, resets=cycles, stopped=cycles,
        runs=cycles, exitState=5, exitWidth=4, exitAddress=0x09000000,
        exitData=5050 if mode == 4 else 7140, failingOp=0, resourceCount=1,
        vmStatus=11, runNs=1, elapsedNs=1000, lastNs=1, worstNs=2,
    )
    (out / f"phase{mode}.json").write_text(json.dumps(record))
    if mode == 5:
        record.update(outstanding=1, completed=calls-1)
        (out / "phase5-timeout.json").write_text(json.dumps(record))
