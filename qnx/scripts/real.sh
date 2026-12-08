#!/bin/sh
# Real run (two boots). Boot 1: three workers check in, no reset for a while,
# then one hangs; deadmand names it and the guest resets. Boot 2: deadmand logs
# the reset cause, then --disarm-on-exit keeps the machine up.
cd /data/deadman || exit 1
. ./common.sh

if [ ! -f ran_once ]; then
    echo "AUTORUN-BEGIN real boot=1"
    touch ran_once
    sync
    ./deadmand --timeout 4000 --tick 100 --grace 5000 --require motor &
    waitdev
    ./demo_worker motor 200 --required &
    ./demo_worker ui 500 &
    ./demo_worker logger 1000 --hang-after 25 &
    sleep 3
    echo "=== healthy phase: all three workers beat, watchdog armed with 4 s timeout"
    i=0
    while [ $i -lt 4 ]; do
        sleep 5
        echo "healthy check $i"
        head -n 1 /dev/deadman
        i=$((i+1))
    done
    echo "=== healthy phase over (about 23 s without a reset); logger hangs soon"
    i=0
    while true; do
        sleep 1
        i=$((i+1))
        echo "tick $i"
    done
else
    echo "AUTORUN-BEGIN real boot=2 (after the reset)"
    ./deadmand --disarm-on-exit --timeout 4000 --tick 100 --grace 5000 &
    DPID=$!
    waitdev
    sleep 3
    head -n 1 /dev/deadman
    if slog2info | grep -q "previous reset was caused by the watchdog"; then
        echo "CHECK: the system log has the deadmand line: the previous reset was caused by the watchdog"
    else
        echo "CHECK FAILED: no 'previous reset' line in the system log"
    fi
    echo "=== stopping deadmand with SIGTERM (disarm requested)"
    kill $DPID
    sleep 12
    echo "still alive 12 s after the disarm"
    echo "AUTORUN-END real"
fi
