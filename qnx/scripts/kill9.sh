#!/bin/sh
# deadmand itself is killed with SIGKILL while armed (two boots).
cd /data/deadman || exit 1
. ./common.sh

if [ ! -f ran_once ]; then
    echo "AUTORUN-BEGIN kill9 boot=1"
    touch ran_once
    sync
    ./deadmand --timeout 4000 --tick 100 --grace 5000 --require motor &
    DPID=$!
    waitdev
    ./demo_worker motor 200 --required &
    ./demo_worker ui 500 &
    ./demo_worker logger 1000 &
    sleep 3
    echo "=== healthy: all three workers beat, watchdog armed, deadmand pid $DPID"
    head -n 1 /dev/deadman
    sleep 5
    head -n 1 /dev/deadman
    echo "=== sending kill -9 to deadmand"
    kill -9 $DPID
    echo "=== kill -9 sent"
    sleep 1
    if kill -0 $DPID 2>/dev/null; then echo "deadmand pid $DPID still exists"; else echo "deadmand pid $DPID is gone"; fi
    i=0
    while true; do
        sleep 1
        i=$((i+1))
        echo "tick $i"
    done
else
    echo "AUTORUN-BEGIN kill9 boot=2 (after the reset)"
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
    sleep 8
    echo "still alive 8 s after the disarm"
    echo "AUTORUN-END kill9"
fi
