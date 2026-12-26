# SPDX-License-Identifier: BSD-2-Clause-Patent
"""Create a private external board definition and link a standalone service, without editing upstream."""

import json
import os
import shutil
import subprocess
import sys
from pathlib import Path

src = Path(__file__).resolve().parents[1]
repo, build = map(lambda a: Path(a).resolve(), sys.argv[1:])
original = repo / "boards/erhai"
target = build / "virt-board"
target.mkdir(exist_ok=True)
for name in ("board.toml", "gop.toml", "erhai.dts"):
    shutil.copyfile(original / name, target / name)
cfg = (original / "modules.toml").read_text()
cfg = cfg.replace('drivers = "../../drivers/board/erhai"', 'drivers = "drivers"')
cfg = cfg.replace("modules = [", 'modules = [\n    "ErhaiGunyah",', 1)
(target / "modules.toml").write_text(cfg)
custom = target / "drivers"
custom.mkdir(exist_ok=True)
obj = build / "native-kexts/ErhaiGunyah"
obj.mkdir(exist_ok=True)
desc = "ErhaiGunyah.json"
for f in [custom / desc, obj.parent / desc]:
    shutil.copyfile(src / "kernel" / desc, f)
(obj / "objects.json").write_text(json.dumps(["/build/native-kexts/ErhaiGunyah/ErhaiGunyah.o"]))
subprocess.run(["bash", src / "tools/compile.sh", obj / "ErhaiGunyah.o"], check=True)
subprocess.run(
    [sys.executable, repo / "tools/build-support/collection.py", build, "--persistent-data"],
    env=dict(os.environ, BOARD_DIR=str(target)),
    check=True,
)
