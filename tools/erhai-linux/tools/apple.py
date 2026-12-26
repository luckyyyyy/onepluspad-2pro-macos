# SPDX-License-Identifier: BSD-2-Clause-Patent
import hashlib
import struct
import subprocess
import tomllib
import zlib
from pathlib import Path

d = tomllib.loads(Path("repo/pins/apple.lock.toml").read_text())
a = next(a for a in d["member"] if a["component"] == "KernelCache")
start = a["header"]
url = d["source"][a["source"]]["url"]
raw = subprocess.check_output(
    [
        "curl",
        "-fsSL",
        "--retry",
        "2",
        "--max-filesize",
        "34000000",
        "-r",
        str(start) + "-" + str(start + a["compressed"] + 1024),
        url,
    ]
)
assert raw[:4] == b"PK\003\004"
off = 30 + sum(struct.unpack_from("<HH", raw, 26))
assert raw[30 : 30 + len(a["file"])] == a["file"].encode()
kc = zlib.decompress(raw[off : off + a["compressed"]], -15)
assert hashlib.sha256(kc).hexdigest() == a["sha256"]
Path("kc/base.im4p").write_bytes(kc)
import runpy
import sys

import lzfse

helper = runpy.run_path("repo/tools/build-support/decompress-kernelcache.py")
main = helper["main"]
main.__globals__["decode_lzfse"] = lzfse.decompress
pin = tomllib.loads(Path("repo/pins/kernel-build.lock.toml").read_text())["desktop_collection"]["sha256"]
Path("kc/driver-inputs").mkdir(exist_ok=True)
sys.argv = [
    "decompress-kernelcache.py",
    "kc/base.im4p",
    "kc/driver-inputs/desktop_collection.bin",
    "--sha256",
    pin,
]
main()
