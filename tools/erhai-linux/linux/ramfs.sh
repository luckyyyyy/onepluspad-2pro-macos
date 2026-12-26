#!/bin/bash
# SPDX-License-Identifier: BSD-2-Clause-Patent
set -eu
cd /out
cat > initramfs.list <<'CPIO'
dir /bin 0755 0 0
dir /sbin 0755 0 0
dir /etc 0755 0 0
dir /sys 0755 0 0
dir /proc 0755 0 0
dir /dev 0755 0 0
nod /dev/console 0600 0 0 c 5 1
nod /dev/null 0666 0 0 c 1 3
file /bin/busybox /bin/busybox 0755 0 0
file /init /out/init 0755 0 0
CPIO
/usr/src/linux-source-6.1/usr/gen_init_cpio -t 0 initramfs.list | gzip -n -1 > ramfs.gz
gzip -dc ramfs.gz | cpio -it
