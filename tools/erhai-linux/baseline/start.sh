#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause-Patent
set -eu
cd /tmp/ev-u
rm -f cmd.in hvc.log uart.log
busybox mkfifo cmd.in
# Use a FIFO so the virtual console receives input after the shell starts.
(
  exec 3>cmd.in
  for i in $(seq 1 50); do
    if grep -q ERHAI_SHELL hvc.log 2>/dev/null; then
      cat benchmark.cmd >&3
      break
    fi
    sleep 1
  done
  sleep 85
) </dev/null >/tmp/feed.log 2>&1 &
timeout 180 busybox chroot . /bin/bash /crosvm.sh </dev/null >/tmp/v.log 2>&1 &
echo "launch $!"
