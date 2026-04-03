#!/bin/bash
# Container entrypoint for fit-sync-usb.
# The Garmin MTP filesystem is mounted on the host via jmtpfs and bind-mounted
# into this container at /media/<device>.  We change into the GARMIN directory
# before executing fit-sync-usb so the "-d ." flag resolves correctly.
set -euo pipefail

DEVICE="${FIT_SYNC_DEVICE:-fenix7pro}"
GARMIN_DIR="/media/${DEVICE}/Internal Storage/GARMIN"

if [ ! -d "$GARMIN_DIR" ]; then
    echo "fit-sync: GARMIN directory not found: $GARMIN_DIR" >&2
    exit 1
fi

cd "$GARMIN_DIR"
exec /usr/local/libexec/fit-sync/fit-sync-usb -d .
