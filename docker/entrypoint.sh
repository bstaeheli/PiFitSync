#!/bin/bash
# Container entrypoint for garmin-endurain-importer — long-running daemon mode.
#
# The container starts as root and runs a permanent supervisor loop that:
#   1. Polls sysfs for the Garmin USB device (091e:5117)
#   2. Mounts the device internally via jmtpfs
#   3. Drops privileges to GARMIN_ENDURAIN_IMPORTER_UID:GARMIN_ENDURAIN_IMPORTER_GID via gosu to run garmin-endurain-importer
#   4. Records sync result, optionally sends Apprise notifications
#   5. Unmounts cleanly and waits for device removal before the next cycle
#
# The host binds /dev/bus/usb into the container — no host-side MTP tools needed.
#
# NOTE: Do NOT pass -d (daemon mode) to garmin-endurain-importer — it would fork from the
# supervisor loop and break lifecycle management.

# ── Init phase (strict error handling) ──────────────────────────────────────
set -euo pipefail

# ── Runtime UID/GID (configurable via environment) ──────────────────────────
GARMIN_ENDURAIN_IMPORTER_UID="${GARMIN_ENDURAIN_IMPORTER_UID:-1000}"
GARMIN_ENDURAIN_IMPORTER_GID="${GARMIN_ENDURAIN_IMPORTER_GID:-1000}"

if [ "${GARMIN_ENDURAIN_IMPORTER_UID}" -eq 0 ] || [ "${GARMIN_ENDURAIN_IMPORTER_GID}" -eq 0 ]; then
    echo "garmin-endurain-importer: refusing to run as root (GARMIN_ENDURAIN_IMPORTER_UID=${GARMIN_ENDURAIN_IMPORTER_UID}, GARMIN_ENDURAIN_IMPORTER_GID=${GARMIN_ENDURAIN_IMPORTER_GID})" >&2
    exit 1
fi

# ── PID lock / state directory ──────────────────────────────────────────────
mkdir -p /run/garmin-endurain-importer
chown "${GARMIN_ENDURAIN_IMPORTER_UID}:${GARMIN_ENDURAIN_IMPORTER_GID}" /run/garmin-endurain-importer

# ── Device and mountpoint ───────────────────────────────────────────────────
DEVICE="${GARMIN_ENDURAIN_IMPORTER_DEVICE:-fenix7pro}"
MOUNTPOINT="/media/${DEVICE}"
mkdir -p "${MOUNTPOINT}"

# ── Optional features ───────────────────────────────────────────────────────
GARMIN_ENDURAIN_IMPORTER_CPE_ENABLED="${GARMIN_ENDURAIN_IMPORTER_CPE_ENABLED:-false}"

# ── Stale mount cleanup (TASK-004 / GUD-003) ───────────────────────────────
if mountpoint -q "${MOUNTPOINT}" 2>/dev/null; then
    echo "garmin-endurain-importer: cleaning stale FUSE mount at ${MOUNTPOINT}"
    fusermount -u "${MOUNTPOINT}" 2>/dev/null || true
fi

# ── SIGTERM trap (TASK-005 / GUD-004) ───────────────────────────────────────
cleanup() {
    echo "garmin-endurain-importer: received SIGTERM, shutting down"
    if mountpoint -q "${MOUNTPOINT}" 2>/dev/null; then
        fusermount -u "${MOUNTPOINT}" 2>/dev/null || true
    fi
    exit 0
}
trap cleanup SIGTERM EXIT

# ── Apprise notification helper (Plan 017) ──────────────────────────────────
# Collects URLs from APPRISE_INFO_URLS and APPRISE_ERROR_URLS based on tag,
# then invokes the apprise CLI.  Errors are logged to stderr, never suppressed.
notify() {
    local tag="$1"; local title="$2"; local body="$3"
    local -a urls=()
    if [ -n "${APPRISE_INFO_URLS:-}" ]; then
        while IFS= read -r url; do
            [ -n "${url}" ] && urls+=("${url}")
        done < <(printf '%s\n' "${APPRISE_INFO_URLS}" | tr ', ' '\n\n')
    fi
    if [ "$tag" = "error" ] && [ -n "${APPRISE_ERROR_URLS:-}" ]; then
        while IFS= read -r url; do
            [ -n "${url}" ] && urls+=("${url}")
        done < <(printf '%s\n' "${APPRISE_ERROR_URLS}" | tr ', ' '\n\n')
    fi
    [ ${#urls[@]} -eq 0 ] && return 0
    apprise -t "${title}" -b "${body}" "${urls[@]}" 2>&1 \
        | while IFS= read -r line; do echo "garmin-endurain-importer: apprise: ${line}" >&2; done || true
}

# ── Main loop (error-tolerant — CON-005) ────────────────────────────────────
# The loop body must NOT exit on recoverable errors. All fallible operations
# use explicit error handling (|| true, if/then) to ensure the loop continues.
echo "garmin-endurain-importer: entering daemon loop for device=${DEVICE}"

while true; do
    # Heartbeat — update on every iteration (GUD-001)
    touch /run/garmin-endurain-importer/loop-alive

    # ── Detect Garmin USB device via sysfs ──────────────────────────────────
    BUSNUM=""
    DEVNUM=""
    for usbdev in /sys/bus/usb/devices/*/; do
        vendor=$(cat "${usbdev}idVendor" 2>/dev/null) || continue
        product=$(cat "${usbdev}idProduct" 2>/dev/null) || continue
        if [ "${vendor}" = "091e" ] && [ "${product}" = "5117" ]; then
            BUSNUM=$(cat "${usbdev}busnum" 2>/dev/null) || continue
            DEVNUM=$(cat "${usbdev}devnum" 2>/dev/null) || continue
            break
        fi
    done

    if [ -z "${BUSNUM}" ] || [ -z "${DEVNUM}" ]; then
        sleep 5
        continue
    fi

    # Zero-pad to 3 digits for jmtpfs -device= argument
    BUSNUM=$(printf "%03d" "${BUSNUM}")
    DEVNUM=$(printf "%03d" "${DEVNUM}")
    echo "garmin-endurain-importer: detected Garmin device at bus=${BUSNUM} dev=${DEVNUM}"

    # ── Wait for MTP readiness (retry up to 10×, 1 s each) ─────────────────
    MTP_OK=false
    for attempt in $(seq 1 10); do
        if jmtpfs -o allow_other "-device=${BUSNUM},${DEVNUM}" "${MOUNTPOINT}"; then
            MTP_OK=true
            break
        fi
        echo "garmin-endurain-importer: jmtpfs attempt ${attempt}/10 failed, retrying..."
        sleep 1
    done

    if [ "${MTP_OK}" != "true" ]; then
        echo "garmin-endurain-importer: MTP mount failed after 10 attempts" >&2
        notify error "Garmin to Endurain Importer mount failed" "Device: ${DEVICE} | after 10 attempts"
        sleep 5
        continue
    fi

    echo "garmin-endurain-importer: MTP mounted at ${MOUNTPOINT}"

    # ── Wait for GARMIN directory (retry up to 15×, 1 s each) ──────────────
    GARMIN_DIR="${MOUNTPOINT}/Internal Storage/GARMIN"
    GARMIN_FOUND=false
    for attempt in $(seq 1 15); do
        if [ -d "${GARMIN_DIR}" ]; then
            GARMIN_FOUND=true
            break
        fi
        echo "garmin-endurain-importer: waiting for GARMIN directory (${attempt}/15)..."
        sleep 1
    done

    if [ "${GARMIN_FOUND}" != "true" ]; then
        echo "garmin-endurain-importer: GARMIN directory not found after 15 s: ${GARMIN_DIR}" >&2
        fusermount -u "${MOUNTPOINT}" 2>/dev/null || true
        sleep 5
        continue
    fi

    # ── CPE / GPS assist data push (TASK-017/019) ────────────────────────────
    if [ "${GARMIN_ENDURAIN_IMPORTER_CPE_ENABLED}" = "true" ]; then
        REMOTESW_DIR="${GARMIN_DIR}/RemoteSW"
        mkdir -p "${REMOTESW_DIR}" || true
        CPE_TMP=$(mktemp /tmp/cpe-XXXXXX.bin)
        CPE_URL="https://api.gcs.garmin.com/ephemeris/cpe/sony/lle?coverage=WEEKS_2&constellations=GPS,GLONASS,GALILEO,QZSS"
        if curl --fail --silent --show-error --max-time 30 -o "${CPE_TMP}" "${CPE_URL}" \
                && [ -s "${CPE_TMP}" ]; then
            if cp "${CPE_TMP}" "${REMOTESW_DIR}/CPE.BIN"; then
                echo "garmin-endurain-importer: CPE.BIN written to ${REMOTESW_DIR}/CPE.BIN"
            else
                echo "garmin-endurain-importer: CPE write to device failed, skipping (sync continues)" >&2
            fi
            rm -f "${CPE_TMP}"
        else
            rm -f "${CPE_TMP}"
            echo "garmin-endurain-importer: CPE download failed, skipping GPS assist data (sync continues)" >&2
        fi
    fi

    # Build SCAN_DIRS array with Activity/ and Monitor/ directories
    SCAN_DIRS=()
    for subdir in Activity Monitor; do
        if [ -d "${GARMIN_DIR}/${subdir}" ]; then
            SCAN_DIRS+=("${GARMIN_DIR}/${subdir}")
        fi
    done

    # Validate SCAN_DIRS and skip if empty
    if [ ${#SCAN_DIRS[@]} -eq 0 ]; then
        echo "garmin-endurain-importer: no Activity or Monitor directories found under ${GARMIN_DIR}" >&2
        fusermount -u "${MOUNTPOINT}" 2>/dev/null || true
        sleep 5
        continue
    fi

    # Invoke garmin-endurain-importer with SCAN_DIRS
    echo "garmin-endurain-importer: starting sync: ${SCAN_DIRS[*]}"
    notify info "Garmin to Endurain Importer device-sync starting" "job_type=device-sync outcome=started reason=sync-started device=${DEVICE}"
    SYNC_EXIT=0
    gosu "${GARMIN_ENDURAIN_IMPORTER_UID}:${GARMIN_ENDURAIN_IMPORTER_GID}" \
        /usr/local/libexec/garmin-endurain-importer/garmin-endurain-importer \
        -p /run/garmin-endurain-importer/garmin-endurain-importer-"${DEVICE}".pid \
        "${SCAN_DIRS[@]}" || SYNC_EXIT=$?

    # ── Record result (REQ-006) ─────────────────────────────────────────────
    if [ "${SYNC_EXIT}" -eq 0 ]; then
        touch /run/garmin-endurain-importer/last-sync-ok
        STATUS="success"
        echo "garmin-endurain-importer: sync completed successfully"
        notify info "Garmin to Endurain Importer device-sync success" "job_type=device-sync outcome=success exit_code=0 reason=sync-complete device=${DEVICE}"
    else
        touch /run/garmin-endurain-importer/last-sync-fail
        STATUS="failure"
        echo "garmin-endurain-importer: sync failed (exit ${SYNC_EXIT})" >&2
        notify error "Garmin to Endurain Importer device-sync failure" "job_type=device-sync outcome=failure exit_code=${SYNC_EXIT} reason=sync-failed device=${DEVICE}"
    fi

    # ── Unmount ─────────────────────────────────────────────────────────────
    fusermount -u "${MOUNTPOINT}" 2>/dev/null || true
    echo "garmin-endurain-importer: unmounted ${MOUNTPOINT}"

    # ── Wait for device removal (poll until USB ID gone) ────────────────────
    echo "garmin-endurain-importer: waiting for device removal..."
    while true; do
        STILL_PRESENT=false
        for usbdev in /sys/bus/usb/devices/*/; do
            vendor=$(cat "${usbdev}idVendor" 2>/dev/null) || continue
            product=$(cat "${usbdev}idProduct" 2>/dev/null) || continue
            if [ "${vendor}" = "091e" ] && [ "${product}" = "5117" ]; then
                STILL_PRESENT=true
                break
            fi
        done
        if [ "${STILL_PRESENT}" != "true" ]; then
            break
        fi
        sleep 5
    done

    echo "garmin-endurain-importer: device removed, ready for next connection"

    # Debounce before next detect cycle
    sleep 2
done
