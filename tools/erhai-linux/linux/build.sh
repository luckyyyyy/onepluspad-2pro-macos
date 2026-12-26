#!/bin/bash
# SPDX-License-Identifier: BSD-2-Clause-Patent
# Starts from the source directory. All outputs are written into a new private directory.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
dst=${1:?new payload directory}
mkdir -m 700 "$dst"
cp "$here"/{init,pci.sh,kernel.sh,tree.py,ramfs.sh,disk-init,disk.sh} "$dst/"
docker run --rm -v "$(cd "$dst" && pwd):/out" rust:1.97-bookworm bash -ec '
    apt-get update
    DEBIAN_FRONTEND=noninteractive apt-get install --no-install-recommends -y linux-source-6.1 bc flex bison libssl-dev libelf-dev cpio device-tree-compiler busybox-static e2fsprogs dash wget ca-certificates fio sysbench iproute2 python3
    cd /usr/src
    tar xf linux-source-6.1.tar.xz
    cd linux-source-6.1
    bash /out/kernel.sh
    bash /out/pci.sh
    cd /out
    bash ramfs.sh
    bash disk.sh
    python3 tree.py 128 1 0 base
    python3 tree.py 256 4 0 quad
    for i in 256 2048; do python3 tree.py $i 4 4 disk$i --root --extra "random.trust_cpu=on"; done
    python3 tree.py 2048 4 4 fast2048 --root --extra "random.trust_cpu=on loglevel=3"
    sha256sum Image root.img ramfs.gz disk2048.dtb
'
