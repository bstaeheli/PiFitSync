PiFitSync automatically pulls FIT files from a Garmin device into local
storage on the Raspberry Pi via a Docker container.  This document describes
the current implemented architecture.

# Deployment model

Docker is the primary supported deployment method.  The repository ships a
multi-stage `Dockerfile` and Docker Compose definitions for the long-running
device-sync daemon.  The repository also ships reference systemd oneshot
service/timer assets for replay and refresh operations in `src/` for operators
who want host-managed scheduling around the same `fit-sync-usb` binary.  On
desktop hosts, an optional host udev rule (`docker/99-garmin-no-gvfs.rules`)
may still be installed to stop GVFS from claiming the watch before the
container can mount it.

The container runs as a long-lived daemon that polls for a connected Garmin
USB/MTP device, mounts it internally with `jmtpfs`, runs `fit-sync-usb` to
sync FIT files, unmounts, and loops.

# Container lifecycle

1. The entrypoint starts as root and drops to a configurable UID/GID via
   `gosu`.
2. On each poll cycle the entrypoint checks for a USB device matching the
   configured vendor:product ID (currently hardcoded for the Garmin Fenix 7
   Pro, `091e:5117`).
3. If a device is found, `jmtpfs` mounts it inside the container at
   `/media/<FIT_SYNC_DEVICE>`.
4. `fit-sync-usb` runs against the mounted GARMIN directory.
5. After sync, the device is unmounted with `fusermount -u`.
6. The entrypoint touches `/run/fit-sync/loop-alive` for the Docker
   HEALTHCHECK and sleeps before the next poll.

Push notifications for sync events are sent via
[Apprise](https://github.com/caronc/apprise) when `APPRISE_INFO_URLS` or
`APPRISE_ERROR_URLS` environment variables are configured.

# `fit-sync-usb` processing flow

`fit-sync-usb` is the core C++ binary.  Its current behaviour:

1. Recursively scan the provided GARMIN directory.
2. Read each `.fit` file.
3. Extract FIT metadata from `FileId`.
4. Copy the file into local storage based on device serial number and FIT
   file type.
5. If Endurain is enabled and the file type is `Activity`, upload to Endurain.
6. If Endurain is enabled and the file type is `Monitoring`, parse step/sleep
   data and upload health records to Endurain.

Local storage remains the primary output.  The default archive path is:

`/var/lib/fit-sync/FitSync/<device_serial>/<type-directory>/`

Type directories include `Activities`, `Monitoring`, `Workouts`, etc.

# Optional Endurain upload

Endurain integration is configured entirely through environment variables
(`ENDURAIN_URL`, `ENDURAIN_USERNAME`, `ENDURAIN_PASSWORD`).

Current implemented behaviour:

- Endurain is disabled when `ENDURAIN_URL` is empty or `ENDURAIN_ENABLED` is
  `false`.
- Local copy always remains the first-class output.
- `Activity` FIT files are uploaded via `POST /api/v1/activities/create/upload`.
- Monitor FIT files are copied locally; steps and sleep data are parsed and
  uploaded to Endurain via `POST /api/v1/health/steps` and
  `POST /api/v1/health/sleep`.
- Health uploads are deduplicated in a separate SQLite table.
- Upload failure does not block local copy or the rest of the sync run.
- Successfully uploaded files are deduplicated through a local SQLite DB.
- At startup, phantom Monitor dedup records from earlier versions are
  automatically purged.

## Endurain state

| Path | Purpose |
|---|---|
| `/var/lib/fit-sync/endurain-upload-state.db` | SQLite dedup DB for activity and health uploads |
| `/var/lib/fit-sync/endurain-auth-state.json` | OAuth refresh-token state |

The dedup identity covers `device_serial`, `fit_time_created`,
`fit_file_type`, and `file_name`.

# Build

The `Makefile` builds two targets:

- `fit-sync-usb` — the core sync binary
- `endurain-tests` — unit/integration test binary

Link dependencies: `libcurl`, `jsoncpp`, `sqlite3`, `librt` (Linux).

The ANT protocol header `AntMessage.h` is retained because `Storage.h` uses
the `AntfsFileSubType` enum defined there for FIT file type classification.
The ANT protocol implementation files (`AntMessage.cpp`, `AntReadWrite.cpp`,
`AntStick.cpp`, `AntfsSync.cpp`) are no longer compiled — they were only
needed by the removed `fit-sync-ant` binary.

# Planned extension points

The items in this section are planned next steps.  They are not implemented.

## Structured archive and device cleanup

Planned future behaviour:

- Archive local `Activity` FIT files into a date-based hierarchy.
- Archive local monitoring FIT files into a separate date/week-based hierarchy.
- Add retention-based cleanup of old files from the device.
- Only delete from the device after successful local archival.

## Multi-device Docker support

The Docker entrypoint currently hardcodes the Fenix 7 Pro USB ID.  Extending
to additional devices (FR945, FR965, Edge 540/840, Wahoo Bolt) would require
a configurable device-ID map in the entrypoint.
