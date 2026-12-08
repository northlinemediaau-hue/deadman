#!/bin/sh
# Run in a QEMU guest that was started WITHOUT the watchdog device (no -device i6300esb).
# deadmand must say why it cannot start, exit with status 1 and not create the device node.
cd /data/deadman || exit 1
. ./common.sh
echo "AUTORUN-BEGIN nodevice"
echo "=== is the watchdog device (vendor 8086, device 25ab) on the PCI bus?"
if pci-tool -v | grep -q "8086/25ab"; then
    echo "NODEVICE: device 8086/25ab present (unexpected, the test is void)"
else
    echo "NODEVICE: device 8086/25ab not present, as intended"
fi
echo "=== deadmand with the real device requested"
./deadmand --timeout 4000 --tick 100 --grace 5000 &
P=$!
sleep 4
if kill -0 $P 2>/dev/null; then
    echo "NODEVICE FAIL: deadmand keeps running"
    kill $P
else
    wait $P
    echo "NODEVICE: deadmand exit status $?"
fi
if [ -e /dev/deadman ]; then
    echo "NODEVICE FAIL: /dev/deadman exists"
else
    echo "NODEVICE: /dev/deadman was not created"
fi
echo "AUTORUN-END nodevice"
