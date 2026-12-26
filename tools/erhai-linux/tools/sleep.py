# SPDX-License-Identifier: BSD-2-Clause-Patent
"""Require either real resume or refusal visible in pmset plus live VM proof."""

import re
import sys
from pathlib import Path

folder = Path(sys.argv[1])
log = (folder / "power.log").read_text()
vm = (folder / "vm.log").read_text()
beats = list(map(int, re.findall(r"^BEAT_(\d+)$", vm, re.MULTILINE)))
if not beats or beats != list(range(len(beats))) or "release ok=1" not in vm:
    raise ValueError("guest heartbeat or release failure")
passed = 0
blocked = 0
trials = log.split("trial ")[1:]
if [x.splitlines()[0] for x in trials] != [str(i) for i in range(1, 11)]:
    raise ValueError("Missing or repeated sleep trials")
previous = 1
for trial in trials:
    seq = re.findall(r"suspends (\d+) \(aborted (\d+)\)", trial)
    a, b = map(int, re.search(r"beats (\d+) (\d+)", trial).groups())
    if not previous <= a < b <= len(beats) or "pmset rejected" in trial:
        raise ValueError("Failed request or reused heartbeat interval")
    previous = b
    ok = (
        len(seq) == 2
        and int(seq[1][0]) > int(seq[0][0])
        and seq[1][1] == seq[0][1]
    )
    refused = (
        len(seq) == 2
        and seq[0] == seq[1]
        and "sleep prevented by vmm" in trial
        and "Sleeping now" in trial
        and "PreventSystemSleep" in trial
        and "Erhai Linux VM is running" in trial
    )
    print(
        trial.splitlines()[0],
        seq,
        a,
        b,
        "resumed" if ok else "blocked" if refused else "failed",
    )
    blocked += refused
    passed += ok
print("confirmed sleep/wake", passed, "continuous heartbeats", len(beats))
print("visible refusal", blocked)
sys.exit(int(passed + blocked != 10))
