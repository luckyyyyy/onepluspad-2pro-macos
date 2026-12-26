# SPDX-License-Identifier: BSD-2-Clause-Patent
"""Validate one SIGKILL trial and the next VM's clean startup as a pair."""

import re
import sys
from pathlib import Path

d = Path(sys.argv[1])
log = Path(str(d) + ".out").read_text()
events = [line for line in log.splitlines() if "Killed: 9" in line or line.startswith("crash ")]
if len(events) != 20 or any(
    "Killed: 9" not in events[2 * j] or events[2 * j + 1] != f"crash {j + 1}" for j in range(10)
):
    raise ValueError("Expected one SIGKILL before each completed pair")
previous = None
for i in range(1, 11):
    s = (d / f"crash{i}.log").read_text()
    t = (d / f"recover{i}.log").read_text()

    def value(k, s=s):
        return int(re.search(r'"VM' + k + r'" = (\d+)', s)[1])

    clean = value("Cleanups")
    if not (
        value("Outstanding") == 0
        and value("Opens") == clean
        and f"before opened={clean - 1} cleaned={clean - 1} quarantine=0 id=0" in s
        and value("Opens", t) == value("Cleanups", t) == clean + 1
        and value("Outstanding", t) == 0
        and value("CompletedBytes", t) == (2052 + value("ExtraMiB", t)) * 1048576
        and '"VMQuarantined" = No' in t
        and '"VMQuarantined" = No' in s
        and re.search(r"^(?:# )?GUEST_ALIVE$", s, re.MULTILINE)
        and "2048 MiB" in s
        and "cpus=4 tty=/dev/hvc0" in s
        and f"before opened={clean} cleaned={clean} quarantine=0 id=0" in t
        and "done=1 proof=1" in t
        and "release ok=1" in t
        and (previous is None or previous + 2 == clean)
    ):
        raise ValueError(f"failed pair {i}")
    expected = (2048 + 4 + value("ExtraMiB")) * 1024 * 1024
    if value("CompletedBytes") != expected:
        raise ValueError(f"incomplete guest descriptor release in pair {i}")
    (a, page), (b, next_page) = [
        map(int, re.search(r"mem before .*?wired=(\d+) page=(\d+)", r).groups())
        for r in (s, t)
    ]
    if page != next_page:
        raise ValueError("host page size changed")
    print(i, "cleanup", clean, "wired delta before recovery (MiB)", (b - a) * page / 1048576)
    previous = clean
