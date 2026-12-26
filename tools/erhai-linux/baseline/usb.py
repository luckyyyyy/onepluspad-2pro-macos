# SPDX-License-Identifier: BSD-2-Clause-Patent
"""Ubuntu 26.04 userspace on the project's temporary Linux kernel. Scratch files only."""

import hashlib
import sys
from pathlib import Path

from transport import Serial

s = Serial(timeout=100, serial=Path("board.serial").read_text().strip())


def run(cmd, timeout=120):
    print(s.run(cmd, timeout=timeout, quiet=True), flush=True)


def send(path, dest):
    data = Path(path).read_bytes()
    digest = hashlib.sha256(data).hexdigest()
    s.upload(path, dest)
    run(
        f'test "$(sha256sum {dest} | cut -d" " -f1)" = "{digest}" && echo verified-{dest}'
    )


try:
    if sys.argv[1] == "setup":
        run(
            'cat /proc/version; df -h /tmp; ls /dev/gunyah || :; busybox --list | grep -E "chroot|tar|mkfifo"'
        )
        run("mkdir -p /tmp/ev-u /tmp/ev-m")
        for mod in [
            "gunyah_hypercall",
            "gunyah_timer",
            "gunyah",
            "gunyah_platform_hooks",
            "gunyah_rsc_mgr",
            "gunyah_vcpu",
            "gunyah_irqfd",
            "gunyah_ioeventfd",
        ]:
            send(mod + ".ko", "/tmp/ev-m/" + mod + ".ko")
            run("test -d /sys/module/" + mod + " || insmod /tmp/ev-m/" + mod + ".ko")
        run('ls -l /dev/gunyah; grep -iE "Cma|MemTotal" /proc/meminfo')
        send("ubuntu.tar.gz", "/tmp/u.gz")
        run(
            "cd /tmp/ev-u && busybox tar xzf /tmp/u.gz && mount -o bind /dev dev && mount -o bind /proc proc && mount -o bind /sys sys"
        )
        send("Image", "/tmp/ev-u/Image")
        send("root.img.gz", "/tmp/d.gz")
        run("gunzip -c /tmp/d.gz >/tmp/ev-u/root.img && sha256sum /tmp/ev-u/root.img")
        send("crosvm.sh", "/tmp/ev-u/crosvm.sh")
        send("benchmark.cmd", "/tmp/ev-u/benchmark.cmd")
        run("cat /tmp/ev-u/etc/os-release; ls /tmp/ev-u/usr/lib/gunyahvm/crosvm")
    elif sys.argv[1] == "back":
        s.reboot_bootloader()
    elif sys.argv[1] == "cmd":
        run(sys.argv[2], timeout=240)
    elif sys.argv[1] == "send":
        send(sys.argv[2], "/tmp/ev-u/" + Path(sys.argv[2]).name)
finally:
    s.close()
