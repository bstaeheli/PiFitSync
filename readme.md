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

PiFitSync can run inside a Docker container on a server that has multiple
Docker Compose services.  The Garmin device is still mounted on the **host**
via `jmtpfs`; the container only sees the mounted filesystem via a bind mount.

### Prerequisites on the host

```
sudo apt-get install jmtpfs
```

The existing udev rules (`99-fit-sync.rules`) and mount services
(`mount-fenix7pro.service`) must be installed on the host.  Only the **sync**
step moves into Docker; the mount step remains on the host.

### Build the image

From the repository root:

```
docker build -t fit-sync:latest .
```

### Non-root operation

The container starts as root and drops to a non-root UID/GID via `gosu` in
the entrypoint.  The target UID/GID is set via environment variables in
`docker-compose.yml` — no image rebuild is needed to change them.

| Variable | Default | Purpose |
|---|---|---|
| `FIT_SYNC_UID` | `1000` | UID the binary runs as |
| `FIT_SYNC_GID` | `1000` | GID the binary runs as |

The `fit-sync-usb` binary enforces that configuration and state files are
owned by the effective UID of the process (`st_uid == geteuid()` with mode
`0600`).  **If host-side files are not owned by the container UID, the sync
will fail with a clear permission error.**

#### Choosing a UID

The default UID/GID is `1000:1000`.  If another user on the host already uses
UID 1000, set `FIT_SYNC_UID` and `FIT_SYNC_GID` to different values in the
`environment:` block of `docker-compose.yml`.

#### Migrating an existing deployment

`make install` provisions host directories as root.  Before running the new
image you must transfer ownership to the target UID:

```
sudo chown -R <uid>:<gid> /var/lib/fit-sync /etc/fit-sync
```

Existing Endurain state files are root-owned with mode `0600` and need
explicit migration:

```
sudo chown <uid>:<gid> /var/lib/fit-sync/endurain-auth-state.json \
    /var/lib/fit-sync/endurain-upload-state.db
```

> **Warning** — skipping the `chown` step will cause `fit-sync-usb` to exit
> immediately with a `ValidateConfigFile` or `ValidateSecureFile` error on the
> first sync attempt after upgrade.

### Integrate into your existing Docker Compose

Copy the service definition from `docker/docker-compose.fit-sync.yml` into
your own `docker-compose.yml`.  Adjust the `source` paths if your host layout
differs.

### Trigger on device connection

Install the Docker-aware sync service instead of the native one:

```
sudo sed 's|@@COMPOSE_FILE@@|/path/to/your/docker-compose.yml|' \
    docker/sync-fenix7pro-docker.service.in \
    | sudo tee /etc/systemd/system/sync-fenix7pro.service
sudo systemctl daemon-reload
```

The udev rule already starts `sync-fenix7pro.service` when a Fenix 7 Pro is
detected; it will now call `docker compose run --rm fit-sync` instead of the
native binary.

### Persistent data

| Host path | Container path | Purpose |
|---|---|---|
| `/var/lib/fit-sync` | `/var/lib/fit-sync` | FIT archive + Endurain state DB |
| `/etc/fit-sync` | `/etc/fit-sync` (read-only) | Endurain credentials |
| `/media/fenix7pro` | `/media/fenix7pro` (read-only) | Garmin MTP mount |

The `/var/lib/fit-sync` directory is **not** managed inside the container.
Create it on the host before first run and set ownership to the target UID
(default 1000):

```
sudo install -d -o root -g root -m 0750 /var/lib/fit-sync
sudo install -d -o root -g root -m 0750 /var/lib/fit-sync/FitSync
sudo chown -R <uid>:<gid> /var/lib/fit-sync /etc/fit-sync
```

### Supporting other devices

Set the `FIT_SYNC_DEVICE` environment variable in the compose service to match
the device mount point name (e.g. `fr965`, `edge540`).  Add a corresponding
mount volume entry for that device's `/media/<device>` path.
