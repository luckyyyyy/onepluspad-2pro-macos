# SPDX-License-Identifier: BSD-2-Clause-Patent
import runpy
import struct
import subprocess
import sys
from hashlib import sha256
from pathlib import Path

base = Path(sys.argv[1]).resolve()
src = base / "src"
d = base / "update"
b = (d / "BOOT.BIN").read_bytes()
k, t, s, c = struct.unpack_from("<4I", b)
assert 1040 + k + t + s + c == len(b)
assert (
    sha256(b[1040 : 1040 + k]).hexdigest()
    == "49aa48faad3f19421983cc2eb8637e53abf45851721fc9b5854b959f0f4c77d7"
)
kc = Path("kernelcollection-persistent.bin").read_bytes()
assert len(kc) == k and b"GH500: mode=" in kc
tree = bytearray(b[1040 + k : 1040 + k + t])
match = []


def visit(offset, parent=""):
    np, nc = struct.unpack_from("<II", tree, offset)
    start = offset
    offset += 8
    name = ""
    for i in range(np):
        key, n = struct.unpack_from("<32sI", tree, offset)
        offset += 36
        if key.rstrip(b"\0") == b"name":
            name = tree[offset : offset + n].rstrip(b"\0").decode()
        offset += (n + 3) & ~3
    if name == "chosen" and parent == "device-tree":
        match.append((start, np, offset))
    for i in range(nc):
        offset = visit(offset, name)
    return offset


assert visit(0) == t and len(match) == 1
start, count, off = match[0]
assert b"erhai-gh-rm-diag" not in tree
tree[off:off] = struct.pack("<32sI40x", b"erhai-gh-rm-diag", 40)
struct.pack_into("<I", tree, start, count + 1)
match.clear()
assert visit(0) == len(tree) and len(match) == 1
mode = int(sys.argv[3])
if mode not in (1, 2, 3, 4, 5, 6):
    raise ValueError(
        "select 1 for read-only 2 for VMID cycles or 3 for memory cycles, 4 for one ARM64 guest, 5 for 20 ARM64 guests, 6 for the Linux VMM"
    )
args = b[16:1040].split(b"\0", 1)[0]
assert b"erhai-gh=" not in args
args += f" erhai-gh={mode}".encode()
if "--wake-test" in sys.argv[4:]:
    assert b"sm8750-sleep-max=" not in args
    args += b" sm8750-sleep-max=5"
assert len(args) < 1024
Path("probe.bin").write_bytes(
    struct.pack("<IIII", k, len(tree), s, c) + args.ljust(1024, b"\0") + kc + tree + b[1040 + k + t :]
)
hook = runpy.run_path(str(src / "tools/boot-hook.py"))
u = hook["read_uefi_input"]((d / "uefi-esp.img").read_bytes())
shim = Path("shim.bin").read_bytes() + u["shim"][-2785280:]
assert struct.unpack_from("<Q", shim, 16)[0] == len(shim)
assert sha256(shim[-2785280:]).hexdigest() == sys.argv[2]
Path("ram-uefi.img").write_bytes(
    hook["write_v2_boot"](shim, b"", u["dtb"], b"", u["version"], u["addresses"])
)
subprocess.run(
    [
        sys.executable,
        src / "tools/boot-hook.py",
        "--no-android",
        "--stage0",
        d / "stage0.bin",
        "--uefi",
        "ram-uefi.img",
        "--bundle",
        "probe.bin",
        "--boot-manager",
        d / "UniXNU.efi",
        "-o",
        "erhai-virt.img",
    ],
    check=True,
)
data = Path("erhai-virt.img").read_bytes()
v = hook["read_uefi_input"](data)
assert (
    v["dtb"] == u["dtb"] and v["shim"][len(shim) : len(shim) + len(b) + 76] == Path("probe.bin").read_bytes()
)
print("RAM-only image verified", len(data), sha256(data).hexdigest())
