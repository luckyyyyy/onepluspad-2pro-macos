# SPDX-License-Identifier: BSD-2-Clause-Patent
"""A stale log or an incomplete unwire must fail even with matching counters."""

import subprocess
import sys
import tempfile
from pathlib import Path


def sample(n, extra=0):
    return f"""before opened={n - 1} cleaned={n - 1} quarantine=0 id=0
mem before free=100 inactive=100 wired=100 page=4096
2048 MiB sg=1 cpus=4 tty=/dev/hvc0
/dev/root / ext4 ro ERHAI_SHELL shell_ms=1 ERHAI_RESULT_5050
1 packets received
reboot: Power down
done=1 proof=1 blk=1 bytes=4096 console=1 net=1 hvc=1
VM 2 ms release ok=1
mem after free=100 inactive=100 wired=100 page=4096
"VMOutstanding" = 0
"VMQuarantined" = No
"VMOpens" = {n}
"VMCleanups" = {n}
"VMExtraMiB" = {extra}
"VMCompletedBytes" = {(2052 + extra) * 1048576}
"""


def check(folder, prefix, second, passed):
    (folder / f"{prefix}1.log").write_text(sample(2))
    (folder / f"{prefix}2.log").write_text(second)
    result = subprocess.run(
        [sys.executable, "tools/stats.py", folder, "--count", "2", "--prefix", prefix],
        capture_output=True,
    )
    if result.returncode != int(not passed) or b"boots 2" not in result.stderr:
        raise RuntimeError(result.stdout + result.stderr)


with tempfile.TemporaryDirectory() as tmp:
    d = Path(tmp)
    check(d, "life", sample(3, 64), True)
    check(d, "life", sample(2), False)
    check(d, "life", sample(3).replace("2151677952", "2151673856"), False)
    check(d, "life", sample(3).replace("opened=2", "opened=1"), False)
    check(d, "recover", sample(4), True)
    check(d, "recover", sample(3), False)
print("PASS distinct lifecycle counters and completed bytes")
