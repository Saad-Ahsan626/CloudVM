#!/bin/bash

cd "$(dirname "$0")/.." || exit 1

POLICY="${1:-rr}"

make -s || exit 1
rm -f data/vm1_snapshot.img

./bin/manager --policy "$POLICY" &
MANAGER=$!
sleep 1
kill -0 "$MANAGER" 2>/dev/null || exit 1

./bin/vmctl create --cpu 1 --ram 512  --burst 3000 --prio 3
./bin/vmctl create --cpu 1 --ram 512  --burst 2000 --prio 1
./bin/vmctl create --cpu 2 --ram 768  --burst 4000 --prio 2
./bin/vmctl create --cpu 1 --ram 256  --burst 1500 --prio 5
./bin/vmctl create --cpu 1 --ram 1024 --burst 2500 --prio 4

sleep 2
echo
./bin/vmctl list
echo
./bin/vmctl snapshot 1

for _ in $(seq 1 120); do
    if ! ./bin/vmctl list 2>/dev/null | grep -Eq "WAITING|READY|RUNNING|PAUSED"; then
        break
    fi
    sleep 1
done

ZOMBIES=$(ps -o stat= --ppid "$MANAGER" | grep -c '^Z')

./bin/vmctl shutdown
wait "$MANAGER"

echo
./bin/vmctl records

echo
echo "================ checks ================"
echo "Zombie processes before shutdown: $ZOMBIES"
if ipcs -q -m | grep -qi "434c563"; then
    echo "Leftover IPC objects: YES"
else
    echo "Leftover IPC objects: none"
fi
if ls data/vm*.img 2>/dev/null | grep -vq snapshot; then
    echo "Leftover VM disks: YES"
else
    echo "Leftover VM disks: none"
fi
if [ -s data/vm1_snapshot.img ]; then
    echo "Snapshot of vm1: saved"
else
    echo "Snapshot of vm1: MISSING"
fi
echo "Log file: logs/cloudvm.log ($(wc -l < logs/cloudvm.log) lines)"
