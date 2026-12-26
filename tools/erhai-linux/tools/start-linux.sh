#!/bin/bash
# SPDX-License-Identifier: BSD-2-Clause-Patent
# Run as the tablet user with the payload in a trusted directory.
set -euo pipefail
cd "$(dirname "$0")"
if ! /usr/sbin/ioreg -rc ErhaiGunyah -l | grep -q '"Mode" = 6'; then
    echo "The temporary mode-6 kernel is not active. See BUILD.md." >&2
    exit 1
fi
if [[ -f final-sha256.txt ]]; then
    shasum -a 256 -c final-sha256.txt
fi
sudo -v
if [[ -t 0 ]]; then
    old=$(stty -g)
    trap 'stty "$old"' EXIT
    stty raw -echo
fi
sudo -n ./vmm 2048 4 fast2048.dtb "${1:-3600}" -
