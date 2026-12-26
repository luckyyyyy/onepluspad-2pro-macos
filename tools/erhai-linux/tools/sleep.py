# SPDX-License-Identifier: BSD-2-Clause-Patent
"""Require either real resume or refusal visible in pmset plus live VM proof."""

import re
import sys
from pathlib import Path

folder = Path(sys.argv[1])
log = (folder / "power.log").read_text()
vm = (folder / "vm.log").read_text()
beats = list(map(int, re.findall(r"^BEAT_(\d+)$", vm, re.MULTILINE)))
# dash may print its initial prompt on the same line as BEAT_0.
# sleep.sh counts only lines beginning with BEAT_, so keep its indices.
start = int(bool(re.search(r"^# BEAT_0$", vm, re.MULTILINE)))
if not beats or beats != list(range(start, start + len(beats))) or "release ok=1" not in vm:
    raise ValueError("guest heartbeat or release failure")
passed = 0
blocked = 0
trials = log.split("trial ")[1:]
if [x.splitlines()[0] for x in trials] != [str(i) for i in range(1, 11)]:
    raise ValueError("Missing or repeated sleep trials")
previous = 1
last_counters = None
for trial in trials:
    seq = re.findall(r"suspends (\d+) \(aborted (\d+)\)", trial)
    a, b = map(int, re.search(r"beats (\d+) (\d+)", trial).groups())
    if not previous <= a < b <= len(beats) or "pmset rejected" in trial:
        raise ValueError("Failed request or reused heartbeat interval")
    if len(seq) != 2 or (last_counters is not None and last_counters != seq[0]):
        raise ValueError("Sleep counters changed between trials")
    last_counters = seq[1]
    previous = b
    ok = (
        int(seq[1][0]) == int(seq[0][0]) + 1
        and seq[1][1] == seq[0][1]
    )
    refused = (
        seq[0] == seq[1]
        and re.search(r"sleep prevented by (?:[^,()\n]+, *)*vmm(?=,|\)|$)", trial, re.M) is not None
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
