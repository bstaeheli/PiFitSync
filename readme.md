# Sync FIT files on a Raspberry PI

Use a [Raspberry PI](http://www.raspberrypi.org) to dowload FIT files from a
Garmin device and make them available over a network drive.  It can be used
for a complete offline solution of downloading FIT files for use with programs
such as [ActivityLog2](https://github.com/alex-hhh/ActivityLog2)
or [GoldenCheetah](http://www.goldencheetah.org/), without the need to attach
the USB charging cradle to a laptop or having to download them from a web
service.

![Hardware Setup](./hwsetup.jpg)

This works as follows:

* The Raspberry Pi is connected to the local home network
* USB charging cradle is connected to a USB port on the Raspberry Pi
* When a Garmin Device is connected to the cradle for charging, all the FIT
  files are copied off the device onto a local folder.  At the same time,
  updated EPO data (for GPS quick sync) is copied onto the device.
* The downloaded FIT files are shared over a network folder on the local
  network
* On the laptop, the FIT files show up on a network drive and can be imported
  into ActivityLog2 or GoldenCheetah.

There is also support for downloading files using an ANT-FS USB stick, for
older Garmin Devices that use this method.  In that case the download is
initiated when the device comes in range of the Raspberry PI.

## Installation and Setup

### Setup network shares on the Raspberry PI

PiFitSync now uses a root-managed system-service layout. The canonical paths are:

- `/etc/fit-sync` for configuration
- `/var/lib/fit-sync` for durable state
- `/var/lib/fit-sync/FitSync` for archived FIT files
- `/run/fit-sync` for runtime state

If you export the downloaded FIT files over the network, point your share at
`/var/lib/fit-sync/FitSync` instead of a user home directory.

To install samba run the following:

    sudo apt-get install samba samba-common-bin smbclient

Setup a SAMBA password for whichever account should access the exported share.

    sudo smbpasswd -a YOUR_SHARE_USER

To add an exported share for the FIT archive, ensure the archive root exists:

    sudo install -d -o root -g root -m 0750 /var/lib/fit-sync/FitSync

Edit `/etc/samba/smb.conf` to enable user shares with password authenticated
users, add the following to the `[Global]` section (**NOTE** it is unclear why
"wide links=yes" is necessary, as all links are inside the shared folder):

    unix extensions = no
    log level = 3

Also add the following to the end of the same file (`/etc/samba/smb.conf`):

    [FitFiles]
            comment=FIT files downloaded from devices
                valid users = YOUR_SHARE_USER
            read only = yes
            browseable = yes
            follow symlinks = yes
            wide links = yes
                path=/var/lib/fit-sync/FitSync

### Install PiFitSync

#### Install other prerequisites

Packages `libudev`, `git`, `python3`, `rsync`, `libusb`, `jmtpfs`, `libcurl`,
`jsoncpp` and `sqlite3` development files need to be installed first:
  
    sudo apt-get install libudev-dev git rsync libusb-1.0-0-dev jmtpfs libcurl4-openssl-dev libjsoncpp-dev libsqlite3-dev

#### Build and install FitSync

Clone this repository on the Raspberry PI and run the following commands:

    cd src
    make
    sudo make install

#### Runtime directories

`make install` provisions the canonical configuration, state, archive, and
runtime directories. The setup service also recreates `/run/fit-sync` on boot
and ensures the required `/etc/fit-sync` and `/var/lib/fit-sync` directories
exist with the expected root-owned permissions.

### Configure Endurain upload

Endurain upload is optional. If `/etc/fit-sync/endurain.conf` does not exist,
`fit-sync-usb` only copies FIT files to local storage.

Create the config file with restrictive permissions:

    sudo install -d -o root -g root -m 0700 /etc/fit-sync
    sudo tee /etc/fit-sync/endurain.conf > /dev/null <<'EOF'
    endurain_url=https://endurain.example
    endurain_username=your-user
    endurain_password=your-password
    endurain_enabled=true
    endurain_verify_tls=true
    EOF
    sudo chmod 600 /etc/fit-sync/endurain.conf

Successful Activity FIT uploads are tracked in
`/var/lib/fit-sync/endurain-upload-state.db`. The state database directory is
created automatically when uploads are enabled. If the database is missing,
unwritable or corrupt, uploads are disabled for that run and local FIT file
copying continues.

Monitor FIT files (steps, sleep, heart rate) are copied to local storage.
Steps and sleep data are also parsed from Monitor FIT files and uploaded to
Endurain via `POST /api/v1/health/steps` and `POST /api/v1/health/sleep`.
Successfully uploaded health records are deduplicated in a separate SQLite
table to avoid re-sending data across runs.

Refresh-token state is stored in `/var/lib/fit-sync/endurain-auth-state.json`.
Run bootstrap and sync commands as root so the root-owned config and state
files match the supported system-service model.

**After upgrading**, re-run the bootstrap to obtain a token with the
`health:write` scope (required for health data upload):

    sudo fit-sync-usb --endurain-login

### Monitoring and Diagnosing faults

The application will log its messages at `/var/log/syslog`

## Docker / Docker Compose Deployment

PiFitSync runs as a **long-running Docker daemon** that owns the full
USB/MTP/sync lifecycle.  The container detects the Garmin device, mounts it
internally with `jmtpfs`, syncs FIT files, unmounts, and waits for the next
plug-in event — all without any host-side MTP tools or trigger services.

### Prerequisites on the host

*   Docker and Docker Compose (v2+)
*   `jmtpfs` is **not** needed on the host — the container handles MTP mounting
    internally
*   Create the host state directories, owned by `FIT_SYNC_UID:FIT_SYNC_GID`
    (default `1000:1000`):

```
sudo install -d -o 1000 -g 1000 -m 0750 /var/lib/fit-sync
sudo install -d -o 1000 -g 1000 -m 0750 /var/lib/fit-sync/FitSync
sudo install -d -o root -g root -m 0700 /etc/fit-sync
```

`/etc/fit-sync/endurain.conf` must be created manually with mode `0600` and
owned by `FIT_SYNC_UID` (see [Configure Endurain upload](#configure-endurain-upload) above).

### Build the image

From the repository root:

```
docker build -t fit-sync:latest .
```

### Environment variables

| Variable | Default | Purpose |
|---|---|---|
| `FIT_SYNC_DEVICE` | `fenix7pro` | Device label used for mountpoint `/media/<device>` |
| `FIT_SYNC_UID` | `1000` | UID the sync binary runs as; must own host bind-mounted paths |
| `FIT_SYNC_GID` | `1000` | GID the sync binary runs as |
| `NTFY_URL` | *(empty)* | Optional ntfy topic URL for push notifications; leave empty to disable |

### Non-root operation

The container starts as root and drops to a configurable non-root UID/GID via
`gosu` in the entrypoint.  Set the target user in the `environment:` block of
your `docker-compose.yml` — no image rebuild is needed to change them.

The `fit-sync-usb` binary enforces that configuration and state files are
owned by the effective UID of the process (`st_uid == geteuid()`, mode
`0600`).  Host-side bind-mounted paths (`/var/lib/fit-sync`,
`/etc/fit-sync`) must therefore be owned by the same UID/GID.

Pick any non-zero UID/GID that matches the owner of your bind-mounted host
paths.  If the default `1000:1000` conflicts with an existing host user,
change both variables in the compose `environment:` block.

### Integrate into your existing Docker Compose

Copy the service definition from `docker/docker-compose.fit-sync.yml` into
your own `docker-compose.yml`.  Adjust the `source` paths if your host layout
differs.

> **Note:** The service requires `privileged: true` for FUSE mounts and USB
> device access inside the container.  A follow-up plan may narrow this to
> specific Linux capabilities (`CAP_SYS_ADMIN` + `/dev/fuse`) once validated
> on the target host.

### Health monitoring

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

### Push notifications (ntfy)

Set the `NTFY_URL` environment variable in your compose file to receive push
notifications after each sync.  The value is the full topic URL — for example:

```yaml
NTFY_URL: "https://ntfy.sh/my-fit-sync-topic"
```

This works with [ntfy.sh](https://ntfy.sh) or any self-hosted ntfy instance.
Each notification includes a title (`fit-sync success` or `fit-sync failed`)
and a body with the device label and ISO-8601 timestamp.

Leave `NTFY_URL` empty (the default) to disable notifications.

### Persistent data

| Host path | Container path | Purpose |
|---|---|---|
| `/var/lib/fit-sync` | `/var/lib/fit-sync` | FIT archive + Endurain state DB |
| `/etc/fit-sync` | `/etc/fit-sync` (read-only) | Endurain credentials |
| `/dev/bus/usb` | `/dev/bus/usb` | USB device nodes for internal MTP mounting |

The `/var/lib/fit-sync` directory is **not** managed inside the container.
Create it on the host before first run, owned by `FIT_SYNC_UID:FIT_SYNC_GID`
(replace `1000` with your chosen UID/GID):

```
sudo install -d -o 1000 -g 1000 -m 0750 /var/lib/fit-sync
sudo install -d -o 1000 -g 1000 -m 0750 /var/lib/fit-sync/FitSync
```

### Supporting other devices

Set the `FIT_SYNC_DEVICE` environment variable in the compose service to match
the device label (e.g. `fr965`, `edge540`).  The USB vendor:product ID
(`091e:5117`) is currently hardcoded for the Garmin Fenix 7 Pro; supporting
additional IDs would require extending the entrypoint.

### Note on the deprecated host trigger service

The file `docker/sync-fenix7pro-docker.service.in` is **deprecated**.  The
long-running daemon model replaces the host-side systemd trigger chain.

If you previously installed the host trigger service, remove it:

```
sudo systemctl disable --now sync-fenix7pro.service
sudo rm /etc/systemd/system/sync-fenix7pro.service
sudo systemctl daemon-reload
```
