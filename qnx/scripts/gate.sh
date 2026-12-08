#!/bin/sh
# Gate check, one boot: the watchdog device is present, deadmand finds it, arms it
# and the arming is confirmed by reading the registers back; the device node
# has the expected permissions; malformed messages are refused; disarm on exit
# is confirmed. Run by the autorun hook on the target (see docs/BUILD-QNX.md).
cd /data/deadman || exit 1
. ./common.sh
echo "AUTORUN-BEGIN gate"
echo "=== is the watchdog device (vendor 8086, device 25ab) on the PCI bus?"
if pci-tool -v | grep -q "8086/25ab"; then
    echo "GATE: device 8086/25ab present"
else
    echo "GATE: device 8086/25ab NOT present"
fi
echo "=== deadmand with the real device (--disarm-on-exit)"
./deadmand --disarm-on-exit --timeout 4000 --tick 100 --grace 5000 &
DPID=$!
waitdev
sleep 2
head -n 1 /dev/deadman
echo "=== test_target: node permissions and malformed messages"
./test_target /dev/deadman 660
echo "test_target exit status $?"
sleep 2
head -n 1 /dev/deadman
echo "=== stopping deadmand with SIGTERM (disarm requested)"
kill $DPID
sleep 6
echo "still alive 6 s after the disarm"
echo "AUTORUN-END gate"
