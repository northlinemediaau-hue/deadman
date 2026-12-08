# Shared helpers for the test scripts. Source it with: . /data/deadman/common.sh
# Meant for the QNX target (ksh), run as root from /data/deadman.

# Waits up to 20 s for the device node.
waitdev() {
    n=0
    while [ ! -e /dev/deadman ] && [ $n -lt 20 ]; do sleep 1; n=$((n+1)); done
    [ -e /dev/deadman ] || echo "/dev/deadman did not appear"
}

# Stops the deadmand started by the script and every background worker.
stopd() {
    kill $DPID 2>/dev/null
    sleep 1
    kill $(jobs -p) 2>/dev/null
    sleep 1
}
