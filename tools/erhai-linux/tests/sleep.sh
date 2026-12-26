#!/bin/bash
# SPDX-License-Identifier: BSD-2-Clause-Patent
# Use only with a debug RAM image whose sm8750-sleep-max limits unattended sleep.
set -eu
sysctl -n kern.erhai_bootargs | tr ' ' '\n' | grep -Eq '^sm8750-sleep-max=[1-9][0-9]?$' || exit 2
boot=$(sysctl -n kern.bootsessionuuid)
mkdir -m 700 sleep-check
./vmm 2048 4 fast2048.dtb 600 'echo stable >/tmp/sentinel; i=0; while test "$i" -lt 480; do test "$(cat /tmp/sentinel)" = stable || exit 9; echo BEAT_$i; i=$((i+1)); sleep 1; done' >sleep-check/vm.log 2>&1 &
pid=$!
trap 'kill -TERM "$pid" 2>/dev/null || true; wait "$pid" || true' EXIT
for j in {1..60};do grep -q '^BEAT_' sleep-check/vm.log && break; sleep 1; done
grep -q '^BEAT_' sleep-check/vm.log
for i in {1..10};do
    {
        echo "trial $i"
        date
        sysctl -n machdep.sm8750_sleep
        pmset -g assertions | grep -F 'Erhai Linux VM is running'
        pmset -g | grep -E "^ sleep +"
        before=$(grep -c '^BEAT_' sleep-check/vm.log)
        pmset sleepnow || echo "pmset rejected"
        sleep 9
        kill -0 "$pid"
        test "$(sysctl -n kern.bootsessionuuid)" = "$boot"
        sysctl -n machdep.sm8750_sleep
        after=$(grep -c '^BEAT_' sleep-check/vm.log)
        echo "beats $before $after"
        test "$after" -gt "$before"
    } >> sleep-check/power.log 2>&1
done
