#!/bin/sh
# Demo of deadman, to run ON the QNX target (as root).
#   ./demo.sh            real 6300ESB (QEMU started with -device i6300esb);
#                        at the end the machine resets
#   ./demo.sh --dry-run  no hardware; the end is only logged
# Put deadmand and demo_worker in the same directory as this script.
# Run on QNX 8.0 in QEMU on 8 December 2026 (see docs/BUILD-QNX.md).
DIR=$(dirname "$0")
MODE="$1"
cd "$DIR" || exit 1

echo "== starting deadmand $MODE (timeout 4 s, tick 100 ms)"
./deadmand $MODE --timeout 4000 --tick 100 --grace 5000 --require motor &
DPID=$!

n=0
while [ ! -e /dev/deadman ] && [ $n -lt 50 ]; do
    sleep 1; n=$((n+1))
done
[ -e /dev/deadman ] || { echo "/dev/deadman did not appear"; exit 1; }

echo "== three workers register (motor is required; logger will hang after 6 s)"
./demo_worker motor 200 --required &
./demo_worker ui 500 &
./demo_worker logger 1000 --hang-after 6 &
sleep 2

echo "== status while all is healthy"
cat /dev/deadman

echo "== waiting for logger to hang (about 5 s)"
sleep 5
echo "== status after the hang"
cat /dev/deadman
echo "== deadmand has named the program above. Without a goodbye the feed"
echo "== has stopped; the watchdog expires 4 s after the last feed."
sleep 6
echo "== (dry run only reaches this line) cleaning up"
kill $DPID 2>/dev/null
kill $(jobs -p) 2>/dev/null
