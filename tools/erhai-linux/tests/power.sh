#!/bin/bash
# SPDX-License-Identifier: BSD-2-Clause-Patent
# Quiescent display-off sampling, same cable and power settings on both boots.
set -eu
export LC_ALL=C
boot=$(sysctl -n kern.bootsessionuuid)
if pgrep -x vmm >/dev/null; then exit 1; fi
sysctl -n machdep.erhai_boot_guard
ioreg -rc ErhaiGunyah -l|grep -E '"(Mode|VMOpens|VMCleanups|VMOutstanding)" =' || true
for i in {1..12}; do
    test "$boot" = "$(sysctl -n kern.bootsessionuuid)"
    if pgrep -x vmm >/dev/null; then exit 1; fi
    date +%s
    sysctl -n machdep.sm8750_policy |cut -d';' -f4
    ioreg -rc AppleSmartBattery -l | grep -E '"(PowerTelemetryData|Temperature|ExternalConnected|IsCharging|CurrentCapacity)" ='
    ps -Arco pcpu | awk 'NR>1 {s+=$1} END{print "CPU",s}'
    sleep 5
done
