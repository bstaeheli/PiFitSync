Garmin to Endurain Importer is a Docker-first, local-first importer that pulls FIT files from a Garmin device into local storage under the operator's control and optionally uploads supported data into Endurain.

The project is currently developed and tested against a Garmin Fenix 7 Pro. Other Garmin devices with MTP support and a standard GARMIN directory layout may work but are untested.

# Deployment model

Docker is the supported deployment method. The repository ships a multi-stage `Dockerfile`, Compose definitions for the long-running device-sync daemon, and reference oneshot systemd assets for replay and refresh around the same renamed binary.

An optional host udev rule in `docker/99-garmin-no-gvfs.rules` can still be installed on desktop hosts to stop GVFS from claiming the watch before the container mounts it.

The runtime container loops continuously:

1. Poll for the configured Garmin USB device.
2. Mount the device internally with `jmtpfs`.
3. Run `garmin-endurain-importer` against the mounted GARMIN directories.
4. Unmount cleanly.
5. Update `/run/garmin-endurain-importer/loop-alive` for the Docker health check.

# Data and messaging boundary

The sovereignty and offline claim is intentionally narrow:

- Garmin watch capture and local archival work without Garmin Connect or Garmin cloud.
- Local data remains first-class under `/var/lib/garmin-endurain-importer`.
- Endurain upload is optional and still depends on network access to the operator's Endurain instance.

# Core processing flow

`garmin-endurain-importer` currently:

1. Recursively scans the mounted GARMIN directories.
2. Reads each `.fit` file.
3. Extracts FIT metadata from `FileId`.
4. Copies the file into the local archive based on device serial number and FIT file type.
5. Uploads supported activity and health data to Endurain when enabled.

The default archive root is:

`/var/lib/garmin-endurain-importer/archive/<device_serial>/<type-directory>/`

Type directories include `Activities`, `Monitoring`, `Workouts`, and related FIT categories.

# Endurain state

| Path | Purpose |
|---|---|
| `/var/lib/garmin-endurain-importer/endurain-upload-state.db` | SQLite dedup DB for activity and health uploads |
| `/var/lib/garmin-endurain-importer/endurain-auth-state.json` | OAuth refresh-token state |

Upload failure does not block local archival or the rest of the sync run.

# Build surfaces

The `Makefile` builds two primary targets:

- `garmin-endurain-importer`
- `endurain-tests`

# GPS assist data (CPE)

When `GARMIN_ENDURAIN_IMPORTER_CPE_ENABLED=true`, the daemon pushes fresh Compact Predictive Ephemeris data to the device before each sync run:

1. After MTP mount and GARMIN directory detection, before invoking the importer binary.
2. Download a current CPE bundle (~90 KB) from the Garmin public API (`api.gcs.garmin.com`).
3. Write the file to `GARMIN/RemoteSW/CPE.BIN` on the device.
4. On failure, log a warning and continue — CPE never blocks the sync loop.

The CPE bundle covers GPS, GLONASS, Galileo, and QZSS constellations for the Sony CXD5603GF GNSS chip in the Fenix 7 Pro. A fresh copy is fetched every cycle; no local cache is maintained.

# Planned extension points

These items are still planned rather than implemented:

- Structured archive variants for different FIT categories.
- Retention-based cleanup after confirmed local archival and upload success where applicable.
- A configurable Docker device-ID map for broader multi-device support.
