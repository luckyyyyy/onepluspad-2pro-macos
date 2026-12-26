#!/bin/bash
# SPDX-License-Identifier: BSD-2-Clause-Patent
# Run as administrator from the private payload directory on the test tablet.
set -eu
ulimit -c 0
out=${2:?new result directory}
mkdir -m 700 "$out"
boot=$(sysctl -n kern.bootsessionuuid)
check(){
    test "$(sysctl -n kern.bootsessionuuid)" = "$boot"
    local state
    state=$(ioreg -rc ErhaiGunyah -l | grep -E '"VM(Cleanups|Opens|CompletedBytes|AlternateMiB|ExtraMiB|Quarantined|Outstanding)"')
    echo "$state"
    grep -q '"VMQuarantined" = No' <<<"$state"
    grep -q '"VMOutstanding" = 0$' <<<"$state"
    local extra completed
    extra=$(awk '/"VMExtraMiB"/{print $NF}' <<<"$state")
    completed=$(awk '/"VMCompletedBytes"/{print $NF}' <<<"$state")
    test "$completed" = "$(( (2048+4+extra)*1024*1024 ))"
    test "$(awk '/"VMCleanups"/{print $NF}' <<<"$state")" = "$(awk '/"VMOpens"/{print $NF}' <<<"$state")"
}
args=(2048 4 "${DTB:-disk2048.dtb}")
guest='ip route add default via 192.0.2.1; ping -c 1 -W 2 192.0.2.1; echo ERHAI_RESULT_$((100*101/2)); sync; poweroff -f'
case "$1" in
life)
    for i in {1..20}; do
        log="$out/life$i.log"
        ./vmm "${args[@]}" 30 "$guest" >"$log" 2>&1
        check >>"$log"
        grep -q 'reboot: Power down' "$log"
        grep -q '1 packets received' "$log"
        echo "life $i"
    done ;;
crash)
    for i in {1..10}; do
        log="$out/crash$i.log"
        ./vmm "${args[@]}" 45 'echo GUEST_ALIVE; sleep 35' >"$log" 2>&1 &
        pid=$!
        for j in {1..200}; do grep -Eq '^(# )?GUEST_ALIVE[[:space:]]*$' "$log" && break; sleep 0.1; done
        grep -Eq '^(# )?GUEST_ALIVE[[:space:]]*$' "$log"
        kill -KILL "$pid"
        wait "$pid" || test "$?" = 137
        sleep 1
        check >>"$log"
        ./vmm "${args[@]}" 30 "$guest" >"$out/recover$i.log" 2>&1
        check >>"$out/recover$i.log"
        echo "crash $i"
    done ;;
*) exit 2 ;;
esac
sysctl machdep.erhai_boot_guard machdep.sm8750_last_reset machdep.sm8750_last_panic > "$out/health.txt"
