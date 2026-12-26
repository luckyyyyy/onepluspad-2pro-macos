#!/bin/bash
# SPDX-License-Identifier: BSD-2-Clause-Patent
# Run in the private payload directory. Use the numeric IPv4 and ephemeral port
# printed by tests/traffic.py on a separate machine on the test LAN.
set -eu
[[ ${1:-} =~ ^([0-9]{1,3}\.){3}[0-9]{1,3}:[0-9]{1,5}$ ]] || exit 2
log=${2:?new output file}
expected=bb9f8df61474d25e71fa00722318cd387396ca1736605e1248821cc0de3d3af8
set -C
./vmm 2048 4 fast2048.dtb 90 "ip route add default via 192.0.2.1; for i in 1 2 3 4 5; do wget -T 10 -t 1 -O /tmp/test.bin http://$1/erhai/4MiB && sha256sum /tmp/test.bin || break; done; echo ERHAI_RESULT_\$((100*101/2)); sync; poweroff -f" >"$log" 2>&1
[[ $(grep -c "^$expected  /tmp/test.bin" "$log") == 5 ]] || { echo "Five valid downloads required" >&2; exit 1; }
grep -q 'release ok=1' "$log"
