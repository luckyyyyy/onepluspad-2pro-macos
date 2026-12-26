# SPDX-License-Identifier: BSD-2-Clause-Patent
import os
import runpy
import tempfile
from pathlib import Path

src = Path("repo/boot/darwin").resolve()
bk = runpy.run_path("repo/tools/boot-build-kc.py")
shim = runpy.run_path("repo/tools/boot-build-diagnostics.py")["shim"]
from types import SimpleNamespace

fw = bk["FIRMWARE"]
env = SimpleNamespace(
    ramoops_base=fw["ramoops_base"], bark=30000, bite=32000, sequence="bark,bite,control,ping"
)
os.environ["PATH"] = "/opt/homebrew/opt/llvm/bin:/opt/homebrew/opt/lld/bin:" + os.environ["PATH"]
os.environ.pop("SDKROOT", None)
os.environ["C_INCLUDE_PATH"] = str(src)
with tempfile.TemporaryDirectory() as tmp:
    d = Path(tmp)
    code = (
        (src / "shim.c")
        .read_text()
        .replace(
            '#include "Handoff.h"',
            '#include "Handoff.h"\n#include "'
            + str((Path(__file__).resolve().parents[1] / "boot/handoff.c").resolve())
            + '"',
        )
        .replace("    handoff.panel_gpio =", "    fill_rm(handoff.bundle, fdt);\n    handoff.panel_gpio =")
    )
    (d / "entry.c").write_text(code)
    fd = Path("kc/erhai-esp.fd").read_bytes()
    prefix = shim(d, len(fd), fw, env, main=d / "entry.c")
    print("shim", len(prefix), "fd", len(fd))
    Path("shim.bin").write_bytes(prefix)
