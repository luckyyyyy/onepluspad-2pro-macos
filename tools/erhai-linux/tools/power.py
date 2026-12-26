# SPDX-License-Identifier: BSD-2-Clause-Patent
"""Summarise 12 display-off SystemLoad samples from tests/power.sh."""

import re
import sys
from pathlib import Path
from statistics import median


def summarise(path):
    text = Path(path).read_text()
    if not text.startswith("healthy;"):
        raise ValueError("boot health check not complete")
    samples = re.split(r"^\d{10}$", text, flags=re.MULTILINE)[1:]
    if len(samples) != 12:
        raise ValueError("incomplete power sample series")
    fields = {
        "mW": r'"SystemLoad"=(\d+)',
        "CPU%": r"^CPU ([0-9.]+)",
        "temperature": r'"Temperature" = (\d+)',
        "battery%": r'"CurrentCapacity" = (\d+)',
    }
    print(path)
    for sample in samples:
        if "display off" not in sample or '"ExternalConnected" = Yes' not in sample:
            raise ValueError("display or power source changed")
    for key, pattern in fields.items():
        nums = [float(re.search(pattern, s, re.MULTILINE)[1]) for s in samples]
        if key == "temperature":
            nums = [x / 100 for x in nums]
        print(key, "min", min(nums), "median", median(nums), "max", max(nums))


for filename in sys.argv[1:]:
    summarise(filename)
