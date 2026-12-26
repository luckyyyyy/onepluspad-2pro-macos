#!/bin/bash
# SPDX-License-Identifier: BSD-2-Clause-Patent
# Prepare Ubuntu 26.04 arm64 userspace and the maintainer's published crosvm in a staging directory.
set -euo pipefail
cd "${1:?directory with Image and root.img}"
curl --fail --location --retry 3 https://github.com/yzddmr6/GunyahVM/releases/download/v1.8.0/gunyahvm_1.8.0-1_arm64.deb -o gvm.deb
echo "c28e2cf713b7c5320efa0ac810e9fe5aa20d2e0c0491c6baaf1bd88bf0695ad5  gvm.deb" | shasum -a 256 -c -
docker run -i --rm --platform linux/arm64 -v "$PWD:/out" ubuntu:26.04 /bin/bash -se <<'UBUNTU'
set -eu
dpkg-deb -x /out/gvm.deb /
apt-get update
DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends libegl1 libgles2 libgbm1 libwayland-client0 libjpeg-turbo8 libepoxy0 libdrm2 libcap2
dst=/tmp/benchroot
mkdir -p "$dst"/{dev,sys,run,tmp,proc,etc,bin}
cp -L /etc/os-release "$dst"/etc/
cd /
for x in /usr/lib/gunyahvm/crosvm/crosvm /bin/bash /usr/bin/timeout /usr/bin/cat /usr/bin/grep; do
    cp -L --parents "$x" "$dst"
    for f in $(ldd "$x"|awk '{for(i=1;i<=NF;i++)if($i ~ /^\//)print $i}'); do
        cp -L --parents "$(realpath -s "$f")" "$dst"
    done
done
cd "$dst"
tar czf /out/ubuntu.tar.gz .
UBUNTU
gzip -1c root.img >root.img.gz
