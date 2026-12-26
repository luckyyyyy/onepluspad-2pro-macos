# SPDX-License-Identifier: BSD-2-Clause-Patent
"""Validate one SIGKILL trial and the next VM's clean startup as a pair."""

import re
import sys
from pathlib import Path

d = Path(sys.argv[1])
log = Path(str(d) + ".out").read_text()
if len(re.findall(r"Killed: 9", log)) != 10:
    raise ValueError("Missing SIGKILL evidence")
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
        and '"VMQuarantined" = No' in s
        and re.search(r"^GUEST_ALIVE$", s, re.MULTILINE)
        and "2048 MiB" in s
        and "cpus=4 tty=/dev/hvc0" in s
        and f"before opened={clean} cleaned={clean} quarantine=0 id=0" in t
        and "done=1 proof=1" in t
        and "release ok=1" in t
        and (previous is None or previous + 2 == clean)
    ):
        raise ValueError(f"failed pair {i}")
    a, b = [int(re.search(r"mem before .*?wired=(\d+)", r)[1]) for r in (s, t)]
    print(i, "cleanup", clean, "wired delta before recovery (MiB)", (b - a) / 256)
    previous = clean
