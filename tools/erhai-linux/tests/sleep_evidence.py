# SPDX-License-Identifier: BSD-2-Clause-Patent
"""One reason or one heartbeat cannot certify a series of ten sleep requests."""

import subprocess
import sys
import tempfile
from pathlib import Path


def check(directory, trials, passed):
    (directory / "power.log").write_text("".join(trials))
    result = subprocess.run(
        [sys.executable, "tools/sleep.py", directory], capture_output=True
    )
    if (result.returncode == 0) != passed:
        raise RuntimeError(result.stdout + result.stderr)


with tempfile.TemporaryDirectory() as tmp:
    d = Path(tmp)
    (d / "vm.log").write_text(
        "".join(f"BEAT_{i}\n" for i in range(11)) + "release ok=1\n"
    )
    reason = "sleep prevented by vmm"
    (d / "reason.txt").write_text(reason)
    rows = [
        f"trial {i}\nsuspends 0 (aborted 0)\nPreventSystemSleep Erhai Linux VM is running\n"
        f"{reason}\nSleeping now...\nsuspends 0 (aborted 0)\nbeats {i} {i + 1}\n"
        for i in range(1, 11)
    ]
    check(d, rows, True)
    resumed = [
        row.replace("suspends 0", f"suspends {i}", 1).replace(
            "now...\nsuspends 0", f"now...\nsuspends {i + 1}"
        )
        for i, row in enumerate(rows)
    ]
    check(d, resumed, True)
    check(d, [row.replace("now...\nsuspends 0", "now...\nsuspends 1") for row in rows], False)
    check(d, rows[:-1], False)
    check(d, rows[:-1] + [rows[0]], False)
    check(d, rows[:-1] + [rows[-1].replace(reason, "")], False)
    check(d, rows[:-1] + [rows[-1].replace("10 11", "10 10")], False)
    check(d, rows[:-1] + [rows[-1].replace("10 11", "1 2")], False)
    check(d, rows[:-1] + [rows[-1] + "pmset rejected\n"], False)
    check(d, [x.replace(reason, reason + "other") for x in rows], False)
    (d / "vm.log").write_text(
        "# BEAT_0\n" + "".join(f"BEAT_{i}\n" for i in range(1, 12)) + "release ok=1\n"
    )
    check(d, [x.replace(reason, "sleep prevented by powerd, vmm)") for x in rows], True)
print("PASS per-trial sleep evidence")
