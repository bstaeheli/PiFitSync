PiFitSync automatically pulls FIT files from supported Garmin and Wahoo
devices into local storage on the Raspberry Pi. The code path is a mix of
udev rules, systemd services, shell helpers, and C++ binaries. This document
describes the current implemented architecture and calls out the next planned
extension points explicitly.

# Current architecture

## MTP device sync pipeline

Most newer supported devices appear as MTP devices. PiFitSync handles them
through a generic pipeline:

1. `99-fit-sync.rules` detects an added USB interface with `ATTR{interface}=="MTP"`
2. udev runs `on-mtp-added`
3. `on-mtp-added.sh` resolves the parent USB device, reads `idVendor`,
   `idProduct`, `busnum`, and `devnum`, and maps the device to a known
   `device_tag`
4. The script stores runtime state in `/var/run/fit-sync/mtp-<device_tag>-device`
   and `/var/run/fit-sync/mtp-<device_tag>-kname`
5. The script starts `mount-<device_tag>.service` and `sync-<device_tag>.service`
6. The mount service keeps `jmtpfs` running while the device is mounted
7. The sync service runs `fit-sync-usb`

Supported MTP devices in the current implementation are:

| Device | USB ID | Device tag | Mount point |
|--------|--------|------------|-------------|
| Garmin Forerunner 945 | `091e:4c29` | `fr945` | `/media/fr945` |
| Garmin Edge 540 | `091e:4fdd` | `edge540` | `/media/edge540` |
| Garmin Edge 840 | `091e:4fde` | `edge840` | `/media/edge840` |
| Garmin Forerunner 965 | `091e:50db` | `fr965` | `/media/fr965` |
| Garmin Fenix 7 Pro | `091e:5117` | `fenix7pro` | `/media/fenix7pro` |
| Wahoo Bolt | `05c6:9039` | `bolt` | `/media/bolt` |

The important change from the older FR945-only setup is that the detection
script is now generic. It does not hardcode a single watch anymore; it routes
to per-device mount and sync services based on the detected USB IDs.

### Device add flow

The relevant udev rule is:

```
SUBSYSTEM=="usb", ACTION=="add", ATTR{interface}=="MTP", RUN+="/usr/local/libexec/fit-sync/on-mtp-added %p"
```

`on-mtp-added.sh` receives the sysfs path for the MTP interface, moves one
level up to the actual USB device, then identifies the supported device.
If the device is known, it writes:

- `/var/run/fit-sync/mtp-<device_tag>-kname`
- `/var/run/fit-sync/mtp-<device_tag>-device`

and starts:

- `mount-<device_tag>.service`
- `sync-<device_tag>.service`

For the Garmin Fenix 7 Pro this means:

- `mount-fenix7pro.service`
- `sync-fenix7pro.service`

### Device remove flow

Removal is also generic. udev runs `on-mtp-removed` for every USB remove
event:

```
SUBSYSTEM=="usb", ACTION=="remove", RUN+="/usr/local/libexec/fit-sync/on-mtp-removed %k"
```

`on-mtp-removed.sh` scans `/var/run/fit-sync/mtp-*-kname`, finds the matching
device tag, stops the corresponding `mount-<device_tag>.service`, and removes
the runtime state files for that device.

### Mount services

Each supported MTP device has its own small mount wrapper script and systemd
service. The wrapper reads `/var/run/fit-sync/mtp-<device_tag>-device` and
passes the bus/device pair to `jmtpfs` so the correct MTP device is mounted.

Example: Fenix 7 Pro

- `mount-fenix7pro.sh` reads `/var/run/fit-sync/mtp-fenix7pro-device`
- `mount-fenix7pro.service` mounts the device on `/media/fenix7pro`
- `ExecStop=/usr/bin/fusermount -u /media/fenix7pro` cleanly unmounts it

The mount services are `Type=forking`, because the mount is only considered
ready after `jmtpfs` has detached and the FUSE mount is active.

### Sync services

Each MTP device also has a dedicated sync service that points `fit-sync-usb`
at the mounted GARMIN directory.

For the Fenix 7 Pro, the current service is:

- working directory: `/media/fenix7pro/Internal Storage/GARMIN`
- command: `fit-sync-usb -p /run/fit-sync/fit-sync-fenix7pro.pid -d .`

This reflects the current implemented device path for the Fenix 7 Pro.

## Legacy USB mass-storage pipeline

Older Garmin devices that appear as block devices still use the older
mass-storage path. udev identifies a device with filesystem label `GARMIN`,
starts `mount-garmin@.service`, then runs `fit-sync-usb.service` and
`fit-sync-epo.service`.

This path still exists and is unchanged by the recent Fenix 7 Pro or Endurain
work.

## `fit-sync-usb` processing flow

`fit-sync-usb` is the common C++ binary used by the USB sync services.
Its current behaviour is:

1. Recursively scan the provided GARMIN directory
2. Read each `.fit` file
3. Extract FIT metadata from `FileId`
4. Copy the file into local storage based on device serial number and FIT file
   type
5. If Endurain is enabled and the file type is `Activity`, attempt upload

Local storage remains the primary output of the sync. The storage path is
under the effective user's home directory:

`$HOME/FitSync/<device_serial>/<type-directory>/`

Examples of current type directories include:

- `Activities`
- `Monitoring`
- `Workouts`

In the default USB service configuration, `fit-sync-usb` is not started with
`-a`, so the normal sync path currently copies `Activity` FIT files only.
The binary can copy more file types when invoked with `-a`, but that is not
how the standard device services are currently wired.

## Optional Endurain upload path

Plan 002 added an optional Endurain integration inside `fit-sync-usb`. This is
an additive step after the local file write, not a replacement for local
storage.

Current implemented behaviour:

- Endurain integration is disabled when the config file is missing
- Local copy always remains the first-class output
- Only `Activity` FIT files are uploaded
- Upload failure does not block the local copy or the rest of the sync run
- Successfully uploaded activities are deduplicated through a local SQLite DB

### Endurain configuration

The current config file path is:

`$HOME/.config/fit-sync/endurain.conf`

The file must pass runtime validation before it is used:

- regular file only
- owned by the effective user
- not readable by group or other

The expected keys are:

- `endurain_url`
- `endurain_username`
- `endurain_password`
- optional: `endurain_enabled`
- optional: `endurain_verify_tls`

### Endurain state database

Successful uploads are tracked in:

`$HOME/FitSyncData/endurain-upload-state.db`

This SQLite database is used to avoid re-uploading activities that already
succeeded in a previous run.

### Endurain request flow

When Endurain is enabled, `fit-sync-usb` does the following for each newly
copied `Activity` FIT file:

1. Check the SQLite state DB to see whether this activity was already uploaded
2. Authenticate against `POST /api/v1/auth/login`
3. Keep the returned bearer token in memory only
4. Upload the FIT file to `POST /api/v1/activities/create/upload`
5. Mark the upload as successful in the SQLite DB only after HTTP success

The current implementation is intentionally scoped to `Activity` uploads only.
Files from `GARMIN/Monitor` are not uploaded yet.

## Build and install wiring

The `Makefile` now builds and installs the Fenix 7 Pro service files and links
`fit-sync-usb` with the libraries needed for Endurain support:

- `libcurl`
- `jsoncpp`
- `sqlite3`

It also installs:

- `mount-fenix7pro.sh`
- `mount-fenix7pro.service`
- `sync-fenix7pro.service`

# Planned extension points

The items in this section are planned next steps. They are not implemented in
the current code.

## Monitor and sleep upload to Endurain

Planned future behaviour:

- upload FIT files from `GARMIN/Monitor`
- reuse the existing Endurain authentication flow
- reuse the same upload endpoint already used for activities
- keep the local copy path as the source of truth

This is explicitly future work. The current implementation does not upload
Monitor or sleep-related FIT files.

## Structured archive and device cleanup

Planned future behaviour:

- archive local `Activity` FIT files into a date-based hierarchy
- archive local monitoring FIT files into a separate date/week-based hierarchy
- add retention-based cleanup of old files from the device
- only delete from the device after successful local archival

This is also explicitly future work. The current implementation copies files
locally and optionally uploads activities to Endurain, but it does not yet
perform structured archive moves or device-side cleanup.
    
