#!/bin/bash
# Container entrypoint for fit-sync-usb.
#
# The container starts as root and drops privileges to FIT_SYNC_UID:FIT_SYNC_GID
# via gosu before exec-ing the binary.  This allows operators to set the UID/GID
# in docker-compose.yml environment without rebuilding the image.
#
# The Garmin MTP filesystem is mounted on the host via jmtpfs and bind-mounted
# into this container at /media/<device>.  We change into the GARMIN working
# directory before executing fit-sync-usb so the positional DIR argument
# resolves to the correct path.
#
# NOTE: Do NOT pass -d (daemon mode) — it would fork and exit PID 1, causing
# Docker to kill the container before the sync completes.
set -euo pipefail

# ── Runtime UID/GID (configurable via environment) ──────────────────────────
FIT_SYNC_UID="${FIT_SYNC_UID:-1000}"
FIT_SYNC_GID="${FIT_SYNC_GID:-1000}"

if [ "${FIT_SYNC_UID}" -eq 0 ] || [ "${FIT_SYNC_GID}" -eq 0 ]; then
    echo "fit-sync: refusing to run as root (FIT_SYNC_UID=${FIT_SYNC_UID}, FIT_SYNC_GID=${FIT_SYNC_GID})" >&2
    exit 1
fi

# ── PID lock directory ──────────────────────────────────────────────────────
# fit-sync-usb unconditionally tries to acquire a PID lock under /run/fit-sync.
# That directory is created by fit-sync-setup.service on the host but does not
# exist inside the container, so we create it here (as root) and chown it.
mkdir -p /run/fit-sync
chown "${FIT_SYNC_UID}:${FIT_SYNC_GID}" /run/fit-sync

# ── GARMIN device path ──────────────────────────────────────────────────────
DEVICE="${FIT_SYNC_DEVICE:-fenix7pro}"
GARMIN_DIR="/media/${DEVICE}/Internal Storage/GARMIN"

if [ ! -d "$GARMIN_DIR" ]; then
    echo "fit-sync: GARMIN directory not found: $GARMIN_DIR" >&2
    exit 1
fi

# ── Drop privileges and exec ────────────────────────────────────────────────
cd "$GARMIN_DIR"
exec gosu "${FIT_SYNC_UID}:${FIT_SYNC_GID}" /usr/local/libexec/fit-sync/fit-sync-usb .
