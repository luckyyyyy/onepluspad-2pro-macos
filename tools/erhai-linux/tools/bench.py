# SPDX-License-Identifier: BSD-2-Clause-Patent
"""Report all five completed runs, keeping both fio units and order explicit."""

import re
import sys
from pathlib import Path
from statistics import median


def parse(path):
    text = Path(path).read_text(errors="replace").replace("\r", "")
    cpu = [
        float(x) for x in re.findall(r"^\s*events per second:\s*([0-9.]+)", text, re.MULTILINE)
    ]
    rows = re.findall(
        r"^\s*read: IOPS=([\d.]+)([kM]?), BW=([\d.]+)([KMG]iB)/s", text, re.MULTILINE
    )
    if len(cpu) != 5 or len(rows) != 10:
        raise ValueError(f"{path}: got {len(cpu)} CPU and {len(rows)} fio trials")
    iops = [float(x) * {"": 1, "k": 1000, "M": 1000000}[unit] for x, unit, _, _ in rows]
    bw = [
        float(y) * {"KiB": 1 / 1024, "MiB": 1, "GiB": 1024}[unit]
        for _, _, y, unit in rows
    ]
    print(path)
    for name, data in [
        ("events/s", cpu),
        ("4k IOPS", iops[::2]),
        ("4k MiB/s", bw[::2]),
        ("1M MiB/s", bw[1::2]),
    ]:
        print(name, data, "median", median(data), "range", min(data), max(data))
    return median(cpu)


if __name__ == "__main__":
    value = parse(sys.argv[1])
    if len(sys.argv) == 3:
        reference = parse(sys.argv[2])
        print(f"CPU ratio {value / reference:.2%}")
        sys.exit(int(value < reference * 0.9))
