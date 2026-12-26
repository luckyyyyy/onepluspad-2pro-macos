# SPDX-License-Identifier: BSD-2-Clause-Patent
"""Validate an IORegistry measurement from the standalone service."""

import argparse
import json
from pathlib import Path

p = argparse.ArgumentParser(description=__doc__)
p.add_argument("data", type=Path)
p.add_argument("--mode", type=int, choices=(1, 2, 3, 4, 5), required=True)
args = p.parse_args()
x = json.loads(args.data.read_text())


def require(ok, reason):
    if not ok:
        raise SystemExit(reason)


mode = args.mode
require(x["Mode"] == mode, "Unexpected boot mode")
require(
    x["passed"] and x["stage"] == 5 and x["error"] == x["hyperError"] == x["rmError"] == 0, "Probe failed"
)
require(int(x["api"], 16) & 0xFFFF == 0x8001 and 0 < x["host"] < 65535, "Bad identification")
require(x["outstanding"] == 0 and x.get("retained", 0) == 0, "An allocation may be outstanding")
cycles = {1: 0, 2: 20, 3: 20, 4: 1, 5: 20}[mode]
calls = 1 + cycles * (10 if mode >= 4 else 4 if mode == 3 else 2)
require(x["submitted"] == x["completed"] == calls and x["cycles"] == cycles, "Incomplete requests")
if mode >= 3:
    require(
        x["retained"] == 0 and x["checked"] == x["lent"] == x["reclaimed"] == cycles,
        "Missing reclaim or page check",
    )
if mode >= 4:
    n = 99 + cycles
    require(
        x["matched"] == x["resets"] == x["stopped"] == cycles and x["runs"] >= cycles,
        "Incomplete vCPU execution",
    )
    require(
        x["exitState"] == 5
        and x["exitWidth"] == 4
        and x["exitAddress"] == 0x09000000
        and x["exitData"] == n * (n + 1) // 2,
        "Unexpected final MMIO store",
    )
    require(
        x["failingOp"] == 0
        and x["resourceCount"] >= 1
        and x["vmStatus"] == 11
        and 0 < x["runNs"] <= x["elapsedNs"],
        "Inconsistent vCPU metrics",
    )
require(x["polled"] == calls + x["empty"] + x["notifications"] + x["stale"], "Inconsistent RX accounting")
require(0 <= x["lastNs"] <= x["worstNs"] <= x["elapsedNs"], "Inconsistent clock")
print(
    f"PASS mode {mode}, {calls} replies, {cycles} cycles, total {x['elapsedNs'] / 1e6:.3f} ms, max RPC {x['worstNs'] / 1e3:.3f} us"
)
