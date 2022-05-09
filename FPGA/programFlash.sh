#!/bin/sh

#### Safe Update Procedure #####
# Download new image to alternate location (BOOT0002.bin).
# Issue console command to boot alternate image -- boot 2
#    (or hold down Display button when pressing Reboot/Recovery button).
# If boot succeeds, download new image to standard location (BOOT.bin).
# Issue console command to boot standard image -- boot
#    (or leave Display button up when pressing Reboot/Recovery button).
#################################

IP="${HSD_IP_ADDRESS=131.243.93.167}"
SRC="BOOT.bin"
DEST="BOOT.bin"

for i
do
    case "$i" in
        *.bin) SRC="$i" ;;
        [0-9]) DEST="BOOT000$i.bin" ;;
        *)     IP="$i" ;;
    esac
done

set -ex
test -r "$SRC"
tftp -v -m binary "$IP" -c put "$SRC" "$DEST"
sleep 5
tftp -v -m binary "$IP" -c get "$DEST" BOOTchk.bin
set +e
if cmp "$SRC" BOOTchk.bin
then
    echo "Flash write succeeded."
    rm BOOTchk.bin
else
    echo "Flash write may have failed!"
fi

