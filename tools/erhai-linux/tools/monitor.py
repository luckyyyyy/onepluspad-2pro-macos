# SPDX-License-Identifier: BSD-2-Clause-Patent
"""Print GH500 lines from the USB serial console, reopening it after re-enumeration."""

import errno
import os
import select
import termios
import time
import tty
from pathlib import Path

port = Path("/dev/cu.usbmodemERHAIDBG1")
deadline = time.monotonic() + 210
lost = (errno.ENOENT, errno.ENXIO, errno.ENODEV, errno.EIO)


def read_lines(fd):
    tty.setraw(fd)
    buf = b""
    while time.monotonic() < deadline:
        if not select.select([fd], [], [], 1)[0]:
            continue
        try:
            data = os.read(fd, 65536)
        except BlockingIOError:
            continue
        if not data:
            return
        *lines, buf = (buf + data).split(b"\n")
        for line in lines:
            if b"GH500:" in line:
                record = line[line.index(b"GH500:") :][:180].rstrip()
                print(record.decode(errors="replace"), flush=True)
                if any(
                    s in record for s in (b"mode=", b"VM_GET_VMID", b"err=", b"missing", b"RM reply error")
                ):
                    raise SystemExit
        buf = buf[-512:]


while time.monotonic() < deadline:
    try:
        fd = os.open(str(port), os.O_RDONLY | os.O_NOCTTY | os.O_NONBLOCK)
        try:
            old = termios.tcgetattr(fd)
            try:
                read_lines(fd)
            finally:
                termios.tcsetattr(fd, termios.TCSANOW, old)
        finally:
            os.close(fd)
    except (OSError, termios.error) as exc:
        if exc.args[0] not in lost:
            raise
    time.sleep(0.15)
raise SystemExit("No final GH500 record before deadline")
