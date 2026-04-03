#!/bin/bash
# Container entrypoint for fit-sync-usb.
# The Garmin MTP filesystem is mounted on the host via jmtpfs and bind-mounted
# into this container at /media/<device>.  We change into the GARMIN working
# directory before executing fit-sync-usb so the positional DIR argument
# resolves to the correct path.
#
# NOTE: Do NOT pass -d (daemon mode) — it would fork and exit PID 1, causing
# Docker to kill the container before the sync completes.
set -euo pipefail

DEVICE="${FIT_SYNC_DEVICE:-fenix7pro}"
GARMIN_DIR="/media/${DEVICE}/Internal Storage/GARMIN"

if [ ! -d "$GARMIN_DIR" ]; then
    echo "fit-sync: GARMIN directory not found: $GARMIN_DIR" >&2
    exit 1
fi

# fit-sync-usb unconditionally tries to acquire a PID lock under /run/fit-sync.
# That directory is created by fit-sync-setup.service on the host but does not
# exist inside the container, so we create it here.
mkdir -p /run/fit-sync

cd "$GARMIN_DIR"
exec /usr/local/libexec/fit-sync/fit-sync-usb .
