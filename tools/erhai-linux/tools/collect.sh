#!/bin/bash
# SPDX-License-Identifier: BSD-2-Clause-Patent
# Run from the development Mac. Only queries a tablet already booted for this trial.
set -euo pipefail
host=${1:?usage: collect.sh user@tablet new-result-directory}
out=${2:?choose a new directory}
base=$(cd "$(dirname "$0")/.." && pwd)
mkdir -m 700 "$out"
out=$(cd "$out" && pwd)
SSH=(ssh -o BatchMode=yes -o ConnectTimeout=8 "$host")
boot() { "${SSH[@]}" 'sysctl -n kern.bootsessionuuid'; }
before=$(boot)
check_boot() {
    if [[ $(boot) != "$before" ]]; then
        echo 'Host rebooted during trial' >&2
        exit 1
    fi
    "${SSH[@]}" 'sysctl -n kern.erhai_bootargs | tr " " "\n" | grep -qx "erhai-gh=5"'
}
check_boot
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
bash "$base/tools/build-user.sh" "$tmp/erhai-virt"
remote=$("${SSH[@]}" 'mktemp -d /private/tmp/erhai-virt.XXXXXXXX')
[[ $remote =~ ^/private/tmp/erhai-virt\.[A-Za-z0-9]{8}$ ]] || exit 2
scp -q -o BatchMode=yes "$tmp/erhai-virt" "$host:$remote/"
"${SSH[@]}" "caffeinate -i /bin/bash -s -- '$remote'" <<'READ' > "$out/phase5.json"
set -eu
trap 'rm -f "$1/erhai-virt"; rmdir "$1"' EXIT
for ((i=0;i<60;i++)); do
    if ioreg -rc ErhaiGunyah -l | grep -q ProbePassed; then
        "$1/erhai-virt"
        exit
    fi
    sleep 2
done
exit 1
READ
python3 "$base/tools/validate.py" --mode 5 "$out/phase5.json"
"${SSH[@]}" 'caffeinate -i /bin/bash -s' <<'HEALTH' > "$out/health.txt"
set -eu
for ((i=0;i<46;i++)); do
    health=$(sysctl -n machdep.erhai_boot_guard)
    if [[ $health == healthy* ]]; then
        printf '%s\n' "$health"
        sysctl machdep.sm8750_last_reset machdep.sm8750_last_panic
        exit
    fi
    sleep 4
done
exit 1
HEALTH
check_boot
cat "$out/health.txt"
