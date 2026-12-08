#!/bin/sh
# Dry-run tests of deadmand (no hardware watchdog), one boot.
cd /data/deadman || exit 1
. ./common.sh
echo "AUTORUN-BEGIN dry"
echo "=== T1 demo.sh --dry-run (three workers, logger hangs)"
ksh ./demo.sh --dry-run
sleep 1
echo "=== T1 end"
echo "=== T2 worker crashes (abort) after 2 s"
./deadmand --dry-run --timeout 4000 --tick 100 --grace 5000 &
DPID=$!
waitdev
./demo_worker steady 500 &
./demo_worker crasher 500 --crash-after 2 &
sleep 5
cat /dev/deadman
stopd
echo "=== T2 end"
echo "=== T3 worker crashes while using a dup()ed descriptor"
./deadmand --dry-run --timeout 4000 --tick 100 --grace 5000 &
DPID=$!
waitdev
./demo_worker dupper 500 --dup --crash-after 2 &
sleep 5
cat /dev/deadman
stopd
echo "=== T3 end"
echo "=== T4 parent crashes but a forked child still holds the descriptor"
./deadmand --dry-run --timeout 4000 --tick 100 --grace 5000 &
DPID=$!
waitdev
./demo_worker parent 500 --child --crash-after 2 &
sleep 5
cat /dev/deadman
stopd
pkill demo_worker 2>/dev/null
echo "=== T4 end"
echo "=== T5 status read in small chunks (dd bs=16)"
./deadmand --dry-run --timeout 4000 --tick 100 --grace 5000 &
DPID=$!
waitdev
./demo_worker steady 500 &
sleep 1
dd if=/dev/deadman bs=16 2>/dev/null
stopd
echo "=== T5 end"
echo "=== T6 node permissions and malformed messages (test_target), mode 0600"
./deadmand --dry-run --mode 0600 --timeout 4000 --tick 100 --grace 5000 &
DPID=$!
waitdev
./test_target /dev/deadman 600
echo "test_target exit status $?"
stopd
echo "=== T6 end"
echo "=== T7 numbers on the command line must be refused (expected exit status 2)"
for a in "--grace abc" "--timeout 5000x" "--tick 0" "--tick -5" "--timeout 99999999999" "--mode 999" "--mode 1000" "--timeout 4000000000 --tick 1100000000"; do
    echo "--- deadmand --dry-run $a"
    ./deadmand --dry-run $a &
    P=$!
    sleep 2
    if kill -0 $P 2>/dev/null; then
        echo "T7 FAIL: deadmand accepted '$a' and keeps running"
        kill $P
        sleep 1
    else
        wait $P
        echo "T7 exit status $?"
    fi
done
echo "=== T7 end"
echo "=== T8 parent crashes, its child started another program (close-on-exec)"
./deadmand --dry-run --timeout 4000 --tick 100 --grace 5000 &
DPID=$!
waitdev
./demo_worker execparent 500 --exec-child --crash-after 2 &
sleep 5
cat /dev/deadman
stopd
pkill sleep 2>/dev/null
echo "=== T8 end"
echo "AUTORUN-END dry"
