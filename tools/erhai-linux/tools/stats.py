# SPDX-License-Identifier: BSD-2-Clause-Patent
"""Check fresh lifecycle log files and report guest / host memory figures in MiB."""

import argparse
import csv
import re
import sys
from pathlib import Path
from statistics import median

ap = argparse.ArgumentParser()
ap.add_argument("dir", type=Path)
ap.add_argument("--prefix", default="life")
ap.add_argument("--count", type=int, default=20)
args = ap.parse_args()
out = csv.writer(sys.stdout)
out.writerow(
    [
        "cycle",
        "pass_boot",
        "shell_ms",
        "release_ms",
        "ram_delta_mib",
        "wired_delta_mib",
        "free_delta_mib",
        "sg",
        "read_bytes",
        "console_ops",
        "network_ops",
        "extra_mib",
        "clean",
    ]
)
previous = None
rows = []
for i in range(1, args.count + 1):
    s = (args.dir / f"{args.prefix}{i}.log").read_text(errors="replace")

    def get(expr, cast=int, s=s, i=i):
        match = re.search(expr, s)
        if not match:
            raise ValueError(f"{i}: missing {expr}")
        return cast(match[1])

    def mem(when, s=s):
        return [
            int(x)
            for x in re.search(
                r"mem " + when + r" free=(\d+) inactive=(\d+) wired=(\d+) page=(\d+)", s
            ).groups()
        ]

    a, b = mem("before"), mem("after")
    if not a[3] or a[3] != b[3]:
        raise ValueError("invalid host page size")
    f, d, w = [(b[j] - a[j]) * a[3] / 1048576 for j in range(3)]
    boot = all(
        t in s
        for t in [
            "2048 MiB",
            "cpus=4 tty=/dev/hvc0",
            "/dev/root / ext4 ro",
            "ERHAI_SHELL",
            "ERHAI_RESULT_5050",
            "reboot: Power down",
            "done=1 proof=1",
            "1 packets received",
            "hvc=1",
        ]
    )
    clean = (
        "release ok=1" in s
        and get(r'"VMOutstanding" = (\d+)') == 0
        and '"VMQuarantined" = No' in s
    )
    opened = get(r'"VMOpens" = (\d+)')
    extra = get(r'"VMExtraMiB" = (\d+)')
    stride = 2 if args.prefix == "recover" else 1
    clean = (
        clean
        and opened == get(r'"VMCleanups" = (\d+)')
        and get(r'"VMCompletedBytes" = (\d+)') == (2048 + 4 + extra) * 1048576
        and f"before opened={opened - 1} cleaned={opened - 1} quarantine=0 id=0" in s
        and (previous is None or opened == previous + stride)
    )
    previous = opened
    row = [
        i,
        boot,
        get(r"shell_ms=([\d.]+)", float),
        get(r"VM ([\d.]+) ms release", float),
        f + d,
        w,
        f,
        get(r"sg=(\d+)"),
        get(r"blk=\d+ bytes=(\d+)"),
        get(r"console=(\d+)"),
        get(r"net=(\d+)"),
        extra,
        clean,
    ]
    out.writerow(row)
    rows.append(row)
for j, name in [
    (2, "shell ms"),
    (3, "total ms"),
    (4, "free+inactive delta MiB"),
    (5, "wired delta MiB"),
    (6, "free delta MiB"),
]:
    vals = [r[j] for r in rows]
    print(name, min(vals), median(vals), max(vals), file=sys.stderr)
print(
    "boots",
    sum(x[1] for x in rows),
    "clean",
    sum(x[-1] for x in rows),
    "abs(delta)<=16 MiB",
    sum(abs(x[4]) <= 16 for x in rows),
    file=sys.stderr,
)
sys.exit(int(not all(r[1] and r[-1] and abs(r[4]) <= 16 for r in rows)))
