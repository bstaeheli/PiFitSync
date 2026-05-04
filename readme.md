# Sync FIT files on a Raspberry PI

Use a [Raspberry PI](http://www.raspberrypi.org) to download FIT files from a
Garmin device and make them available over a network drive.  It can be used
for a complete offline solution of downloading FIT files for use with programs
such as [ActivityLog2](https://github.com/alex-hhh/ActivityLog2)
or [GoldenCheetah](http://www.goldencheetah.org/), without the need to attach
the USB charging cradle to a laptop or having to download them from a web
service.

![Hardware Setup](./hwsetup.jpg)

PiFitSync runs as a **Docker container** that owns the full USB/MTP/sync
lifecycle.  The container detects the Garmin device, mounts it internally with
`jmtpfs`, syncs FIT files, unmounts, and waits for the next plug-in event —
all without any host-side MTP tools or trigger services.

## Prerequisites

*   Docker and Docker Compose (v2+)
*   `jmtpfs` is **not** needed on the host — the container handles MTP
    mounting internally
*   Create the host state directory under `docker/data/fit-sync/lib`, owned by
    `FIT_SYNC_UID:FIT_SYNC_GID` (default `1000:1000`):

```
mkdir -p docker/data/fit-sync/lib
sudo chown -R 1000:1000 docker/data/fit-sync
```

### Optional: prevent GVFS from claiming the device

On desktop hosts running GNOME or another GVFS-aware environment, GVFS may
try to auto-mount the Garmin device before the container can access it.
Install the udev rule shipped in `docker/99-garmin-no-gvfs.rules` to suppress
this:

```
sudo cp docker/99-garmin-no-gvfs.rules /etc/udev/rules.d/
sudo udevadm control --reload-rules
```

### Optional: network-share the FIT archive

If you want to export downloaded FIT files over the network, install Samba:

    sudo apt-get install samba samba-common-bin smbclient

Set up a SAMBA password:

    sudo smbpasswd -a YOUR_SHARE_USER

Add the following to `/etc/samba/smb.conf` in the `[Global]` section:

    unix extensions = no
    log level = 3

And append:

    [FitFiles]
            comment=FIT files downloaded from devices
                valid users = YOUR_SHARE_USER
            read only = yes
            browseable = yes
            follow symlinks = yes
            wide links = yes
                path=/path/to/PiFitSync/docker/data/fit-sync/lib/FitSync

## Build the image

From the repository root:

```
docker build -t fit-sync:latest .
```

## Environment variables

| Variable | Default | Purpose |
|---|---|---|
| `FIT_SYNC_DEVICE` | `fenix7pro` | Device label used for mountpoint `/media/<device>` |
| `FIT_SYNC_UID` | `1000` | UID the sync binary runs as; must own host bind-mounted paths |
| `FIT_SYNC_GID` | `1000` | GID the sync binary runs as |
| `FIT_SYNC_RETENTION_DAYS` | *(empty)* | Optional replay retention window in days; when set, replayed local files are deleted only after confirmed Endurain upload and the configured delay |
| `ENDURAIN_URL` | *(empty)* | Endurain server URL (e.g. `https://endurain.example`); leave empty to disable |
| `ENDURAIN_USERNAME` | *(empty)* | Endurain login username; required when `ENDURAIN_URL` is set |
| `ENDURAIN_PASSWORD` | *(empty)* | Endurain login password; required when `ENDURAIN_URL` is set |
| `ENDURAIN_ENABLED` | `true` | Set to `false` to disable Endurain upload without removing credentials |
| `ENDURAIN_VERIFY_TLS` | `true` | Set to `false` to skip TLS certificate verification |
| `APPRISE_INFO_URLS` | *(empty)* | Comma- or space-separated [Apprise URLs](https://github.com/caronc/apprise) for info events |
| `APPRISE_ERROR_URLS` | *(empty)* | Comma- or space-separated Apprise URLs for failure events; failure events also fan out to `APPRISE_INFO_URLS` |

## Non-root operation

The container starts as root and drops to a configurable non-root UID/GID via
`gosu` in the entrypoint.  Set the target user in the `environment:` block of
your `docker-compose.yml` — no image rebuild is needed to change them.

The `fit-sync-usb` binary runs as the configured UID/GID. The host path bound
to `/var/lib/fit-sync` (for the bundled compose file:
`docker/data/fit-sync/lib`) must be owned by the same UID/GID.

Pick any non-zero UID/GID that matches the owner of your bind-mounted host
paths.  If the default `1000:1000` conflicts with an existing host user,
change both variables in the compose `environment:` block.

## Integrate into your existing Docker Compose

Copy the service definition from `docker/docker-compose.yml` into your own
`docker-compose.yml`.  Adjust the `source` paths if your host layout differs.

> **Note:** The service requires `privileged: true` for FUSE mounts and USB
> device access inside the container.  A follow-up plan may narrow this to
> specific Linux capabilities (`CAP_SYS_ADMIN` + `/dev/fuse`) once validated
> on the target host.

## Health monitoring

The container includes a Docker `HEALTHCHECK` that verifies the daemon loop is
alive.  The entrypoint touches `/run/fit-sync/loop-alive` on every poll cycle;
the HEALTHCHECK verifies this file was modified within the last 90 seconds.

Check container health:

```
docker inspect --format='{{.State.Health.Status}}' <container>
```

The entrypoint also writes sync-result state files after each run:

| File | Meaning |
|---|---|
| `/run/fit-sync/last-sync-ok` | Touched after a successful sync |
| `/run/fit-sync/last-sync-fail` | Touched after a failed sync |

These are inside the container's `/run` tmpfs and reset on container restart.

## Push notifications (Apprise)

PiFitSync uses [Apprise](https://github.com/caronc/apprise) for
notifications, supporting dozens of services (ntfy, Matrix, email, Slack,
Telegram, etc.).

Set `APPRISE_INFO_URLS` and/or `APPRISE_ERROR_URLS` in your compose
`environment:` block.  Each variable accepts a comma-separated or
space-separated list of
Apprise URLs.

**Event routing:**

| Event | Tags | Sent to |
|---|---|---|
| Sync started | info | `APPRISE_INFO_URLS` |
| Sync finished | info | `APPRISE_INFO_URLS` |
| Sync failed | error | `APPRISE_INFO_URLS` + `APPRISE_ERROR_URLS` |
| MTP mount failed | error | `APPRISE_INFO_URLS` + `APPRISE_ERROR_URLS` |
| Replay finished | info | `APPRISE_INFO_URLS` |
| Replay failed | error | `APPRISE_INFO_URLS` + `APPRISE_ERROR_URLS` |
| Refresh finished | info | `APPRISE_INFO_URLS` |
| Refresh failed | error | `APPRISE_INFO_URLS` + `APPRISE_ERROR_URLS` |

Error events fan out to both URL lists so operators who only configure
`APPRISE_INFO_URLS` still receive error notifications.

**Examples:**

```yaml
# ntfy
APPRISE_INFO_URLS: "ntfys://ntfy.sh/my-fit-sync-topic"

# Matrix
APPRISE_INFO_URLS: "matrix://user:password@matrix.example/#room:matrix.example"

# Email (SMTP)
APPRISE_ERROR_URLS: "mailto://user:password@smtp.example?to=alerts@example.com"

# Multiple destinations (comma-separated)
APPRISE_INFO_URLS: "ntfys://ntfy.sh/my-topic,slack://token-a/token-b/token-c"
```

Leave both variables empty (the default) to disable notifications.  Apprise
errors are logged to the container's stderr — they are never silently
suppressed.

## Configure Endurain upload

Endurain upload is optional. Set the `ENDURAIN_URL`, `ENDURAIN_USERNAME`, and
`ENDURAIN_PASSWORD` environment variables to enable it. If `ENDURAIN_URL` is
not set, `fit-sync-usb` only copies FIT files to local storage.

Add the variables to the service `environment:` block in your compose file.

Successful Activity FIT uploads are tracked in
`/var/lib/fit-sync/endurain-upload-state.db`. The state database directory is
created automatically when uploads are enabled. If the database is missing,
unwritable or corrupt, uploads are disabled for that run and local FIT file
copying continues.

Monitor FIT files (steps, sleep, heart rate) are copied to local storage.
They are currently archived only and are not uploaded to Endurain yet. Their
contents can be parsed and distributed to dedicated Endurain API endpoints in a
later phase.

Refresh-token state is stored in `/var/lib/fit-sync/endurain-auth-state.json`.

Archived FIT files can be replayed without a device by running:

    /usr/local/libexec/fit-sync/fit-sync-usb --replay

By default replay scans the whole archive under `/var/lib/fit-sync/FitSync`.
You can limit it to specific archive roots by passing one or more directories
after `--replay`. Replay currently attempts Endurain upload only for archived
Activity FIT files. Monitoring FIT files remain local archive only.

Refresh-only mode uses the persisted refresh token and never falls back to
username/password authentication:

    /usr/local/libexec/fit-sync/fit-sync-usb --refresh

If `FIT_SYNC_RETENTION_DAYS` is set, replay mode deletes local files only
after a confirmed Endurain upload and after the configured number of days has
elapsed. Leaving the variable unset keeps retention disabled.

**After upgrading**, re-run the bootstrap inside the container to obtain a
token with the `health:write` scope (required for health data upload):

    docker compose -f docker/docker-compose.yml exec -u 1000 fit-sync \
      /usr/local/libexec/fit-sync/fit-sync-usb --endurain-login

## CLI help and headless modes

The binary now exposes a unified runtime help page:

    /usr/local/libexec/fit-sync/fit-sync-usb --help

Supported modes are:

- Default sync mode for mounted GARMIN directories
- `--endurain-login` for interactive bootstrap
- `--replay` for replaying archived Activity FIT files to Endurain
- `--refresh` for proactive token refresh using the persisted refresh token only

`-h` and `--help` always print help and exit with status `0`, even if other
flags are present.

## Reference systemd units

The repository ships reference oneshot units for headless replay and proactive
refresh in [src/replay.service.in](src/replay.service.in),
[src/replay.timer](src/replay.timer), [src/refresh.service.in](src/refresh.service.in),
and [src/refresh.timer](src/refresh.timer).

Generate and install them with:

    make -C src install-systemd

The timers are not enabled automatically. Enable them explicitly after review:

    sudo systemctl enable --now replay.timer
    sudo systemctl enable --now refresh.timer

`refresh.timer` runs daily with `Persistent=true`, which keeps a headless
deployment safely inside Endurain's roughly seven-day refresh-token lifetime.

## Secret handling

Do not hardcode `ENDURAIN_*` or `APPRISE_*` credentials directly in a shared
compose file. Prefer one of these patterns:

- Docker secrets for production deployments
- A local `.env` file kept out of version control
- A host-local `/etc/default/fit-sync` file for the reference systemd units

## Persistent data

| Host path | Container path | Purpose |
|---|---|---|
| `docker/data/fit-sync/lib` | `/var/lib/fit-sync` | FIT archive + Endurain state DB |
| `/dev/bus/usb` | `/dev/bus/usb` | USB device nodes for internal MTP mounting |

The `docker/data/fit-sync/lib` directory is **not** managed inside the
container. Create it on the host before first run, owned by
`FIT_SYNC_UID:FIT_SYNC_GID` (replace `1000` with your chosen UID/GID):

```
mkdir -p docker/data/fit-sync/lib
sudo chown -R 1000:1000 docker/data/fit-sync
```

## Supporting other devices

Set the `FIT_SYNC_DEVICE` environment variable in the compose service to match
the device label (e.g. `fr965`, `edge540`).  The USB vendor:product ID
(`091e:5117`) is currently hardcoded for the Garmin Fenix 7 Pro; supporting
additional IDs would require extending the entrypoint.

## Monitoring and diagnosing faults

The application logs to the container's stderr/stdout.  Use `docker logs` to
inspect output.

## Cleaning up a previous native (non-Docker) installation

If you previously ran PiFitSync via the native host-managed systemd/udev
deployment, follow these steps to remove the orphaned artifacts.

### 1. Stop and disable systemd units

```bash
# Stop all PiFitSync services and timers
sudo systemctl stop rwgps-sync.timer
sudo systemctl disable rwgps-sync.timer
for unit in fit-sync-setup fit-sync-ant fit-sync-usb fit-sync-epo \
            mount-garmin@ rwgps-sync \
            mount-fr945 sync-fr945 mount-fr965 sync-fr965 \
            mount-fenix7pro sync-fenix7pro \
            mount-edge540 sync-edge540 mount-edge840 sync-edge840 \
            mount-bolt sync-bolt; do
    sudo systemctl stop "$unit.service" 2>/dev/null
    sudo systemctl disable "$unit.service" 2>/dev/null
    sudo rm -f "/etc/systemd/system/$unit.service"
done
sudo rm -f /etc/systemd/system/rwgps-sync.timer
sudo systemctl daemon-reload
```

### 2. Remove udev rules

```bash
sudo rm -f /etc/udev/rules.d/99-fit-sync.rules
sudo udevadm control --reload-rules
```

### 3. Remove installed binaries and scripts

```bash
sudo rm -rf /usr/local/libexec/fit-sync
```

### 4. Remove stale mount points

```bash
sudo rmdir /media/garmin-edge /media/fr945 /media/fr965 \
           /media/fenix7pro /media/edge540 /media/edge840 \
           /media/bolt 2>/dev/null
```

### 5. Decide on configuration and state data

The following directories may contain data you want to keep (FIT archives,
Endurain state, RWGPS route downloads).  Back them up or remove as needed:

```bash
# Review before deleting:
ls -la /etc/fit-sync/
ls -la /var/lib/fit-sync/

# Remove if no longer needed:
sudo rm -rf /etc/fit-sync
sudo rm -rf /var/lib/fit-sync    # WARNING: deletes FIT archive
```

`/run/fit-sync` is a tmpfs directory that disappears on reboot.
