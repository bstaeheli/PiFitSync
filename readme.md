# Garmin to Endurain Importer

**Repository**: <https://codeberg.org/bstaeheli/garmin-endurain-importer>

Garmin to Endurain Importer is a Docker-first, self-hosted importer that pulls FIT files directly from a Garmin watch over USB/MTP, archives them locally under your control, and optionally uploads supported data into Endurain.

It does not depend on Garmin Connect or Garmin cloud services.

The project is currently developed and tested against a **Garmin Fenix 7 Pro**. Other Garmin devices with MTP support and a standard GARMIN directory layout may work but are untested.

Offline means Garmin watch capture and local data ownership:

- Your Garmin device can be used and synced without Garmin cloud services.
- FIT files are archived locally first.
- Endurain uploads are optional and still require network access to your Endurain instance.

## Deployment model

Docker is the supported deployment model. The container owns the USB detection loop, MTP mount, sync run, and unmount cycle. No host-side MTP tooling is required.

The shipped runtime surfaces use the approved slug:

- Image: `garmin-endurain-importer:latest`
- Compose service: `garmin-endurain-importer`
- Installed binary: `/usr/local/libexec/garmin-endurain-importer/garmin-endurain-importer`
- Durable state root: `/var/lib/garmin-endurain-importer`
- Archive root: `/var/lib/garmin-endurain-importer/archive`

## Quick start

1. Create the durable state directory on the Docker host:

```bash
mkdir -p docker/data/garmin-endurain-importer/lib
sudo chown -R 1000:1000 docker/data/garmin-endurain-importer
```

2. Copy the environment template if you want a local compose env file:

```bash
cp docker/.env.example docker/.env
```

3. Build and start the importer:

```bash
docker build -t garmin-endurain-importer:latest .
docker compose -f docker/docker-compose.yml up -d
```

4. Check the container health:

```bash
docker inspect --format='{{.State.Health.Status}}' garmin-endurain-importer
```

## Host prerequisites

- Docker with Compose v2
- Access to `/dev/bus/usb`
- A writable host path for `docker/data/garmin-endurain-importer/lib`

`jmtpfs` is bundled inside the container. It is not required on the host.

### Optional desktop host rule

Desktop sessions can auto-claim the Garmin watch before Docker gets access. If that applies to your host, install the shipped udev rule:

```bash
sudo cp docker/99-garmin-no-gvfs.rules /etc/udev/rules.d/
sudo udevadm control --reload-rules
```

## Configuration

| Variable | Default | Purpose |
|---|---|---|
| `GARMIN_ENDURAIN_IMPORTER_DEVICE` | `fenix7pro` | Device label used for mountpoint `/media/<device>` |
| `GARMIN_ENDURAIN_IMPORTER_UID` | `1000` | UID the importer runs as; must own host bind-mounted paths |
| `GARMIN_ENDURAIN_IMPORTER_GID` | `1000` | GID the importer runs as |
| `GARMIN_ENDURAIN_IMPORTER_RETENTION_DAYS` | *(empty)* | Optional replay retention window in days |
| `GARMIN_ENDURAIN_IMPORTER_CPE_ENABLED` | `false` | Set to `true` to push fresh GPS assist data (CPE) to the device before each sync |
| `ENDURAIN_URL` | *(empty)* | Endurain base URL; leave empty to disable upload |
| `ENDURAIN_USERNAME` | *(empty)* | Endurain username |
| `ENDURAIN_PASSWORD` | *(empty)* | Endurain password |
| `ENDURAIN_ENABLED` | `true` | Set to `false` to disable upload without removing credentials |
| `ENDURAIN_VERIFY_TLS` | `true` | Set to `false` to skip TLS certificate verification |
| `APPRISE_INFO_URLS` | *(empty)* | Info notification destinations |
| `APPRISE_ERROR_URLS` | *(empty)* | Failure notification destinations |

## Local archive and Endurain upload

Local archival is the primary outcome. Upload to Endurain is additive and best effort.

- Activity FIT files are archived locally and uploaded to Endurain when enabled.
- Monitoring FIT files are archived locally.
- Health data extracted from monitoring files can be uploaded through the dedicated Endurain health endpoints when supported by the current runtime.
- Upload failures do not block local archival.

State files live under `/var/lib/garmin-endurain-importer`:

- `endurain-upload-state.db`
- `endurain-auth-state.json`
- `archive/<device_serial>/...`

## GPS assist data (CPE)

Set `GARMIN_ENDURAIN_IMPORTER_CPE_ENABLED=true` to push fresh GPS assist data (Compact Predictive Ephemeris) to the device before each sync.

When enabled, the importer downloads a current CPE bundle from the Garmin public endpoint and writes it to `RemoteSW/CPE.BIN` on the device. This can reduce GPS cold-start time after the watch has been offline for an extended period.

The download is approximately 90 KB. A fresh copy is fetched on every sync cycle — there is no local cache. If the download fails, a warning is logged and the sync continues normally. The feature is opt-in and disabled by default.

The CPE bundle targets the Sony CXD5603GF GNSS chip (GPS, GLONASS, Galileo, QZSS) and the `GARMIN/RemoteSW/CPE.BIN` path used by the Fenix 7 Pro. Other devices with the same chipset and directory layout should work but are untested.

## Runtime operations

The binary exposes the following headless modes:

- Default sync mode for mounted GARMIN directories
- `--endurain-login` for interactive bootstrap
- `--replay` for replaying archived Activity FIT files
- `--refresh` for proactive token refresh using the persisted refresh token

Examples:

```bash
/usr/local/libexec/garmin-endurain-importer/garmin-endurain-importer --help
/usr/local/libexec/garmin-endurain-importer/garmin-endurain-importer --replay
/usr/local/libexec/garmin-endurain-importer/garmin-endurain-importer --replay /var/lib/garmin-endurain-importer/archive
/usr/local/libexec/garmin-endurain-importer/garmin-endurain-importer --refresh
docker compose -f docker/docker-compose.yml exec -u 1000 garmin-endurain-importer \
  /usr/local/libexec/garmin-endurain-importer/garmin-endurain-importer --endurain-login
```

## Notifications and observability

Apprise notifications are optional. Error events fan out to both info and error URL sets so operators do not silently miss failures when only `APPRISE_INFO_URLS` is configured.

Runtime heartbeat and result files live in `/run/garmin-endurain-importer` inside the container:

- `loop-alive`
- `last-sync-ok`
- `last-sync-fail`

## Reference systemd assets

The repository ships reference oneshot units for replay and refresh in [src/replay.service.in](src/replay.service.in), [src/replay.timer](src/replay.timer), [src/refresh.service.in](src/refresh.service.in), and [src/refresh.timer](src/refresh.timer).

Generate them with:

```bash
make -C src install-systemd
```

These assets are examples for host-managed scheduling around the same renamed binary. Docker remains the supported deployment model.

## Secret handling

Do not commit real `ENDURAIN_*` or `APPRISE_*` credentials.

Use one of these instead:

- A local `.env` file outside version control
- Docker secrets
- A host-local `/etc/default/garmin-endurain-importer` file for the reference systemd units

## Legacy host-managed cleanup

If you previously ran the older native host-managed setup, remove obsolete artifacts rather than mixing them with the Docker deployment.

Review before deleting:

```bash
ls -la /var/lib/garmin-endurain-importer/
sudo rm -rf /usr/local/libexec/garmin-endurain-importer
```

## Maintainer actions outside the repo

Repository-hosting and release metadata changes are tracked in [maintainer-rename-checklist.md](maintainer-rename-checklist.md).

## Acknowledgment

This project builds on the original PiFitSync work by Alex Harsanyi. The original upstream project is available on GitHub at <https://github.com/alex-hhh/PiFitSync>.
