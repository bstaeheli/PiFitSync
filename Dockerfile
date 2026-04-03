# syntax=docker/dockerfile:1
# ── Stage 1: build ──────────────────────────────────────────────────────────
FROM debian:trixie-slim AS builder

RUN apt-get update && apt-get install -y --no-install-recommends \
        build-essential \
        g++ \
        make \
        pkg-config \
        libusb-1.0-0-dev \
        libcurl4-openssl-dev \
        libjsoncpp-dev \
        libsqlite3-dev \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /build
COPY src/ ./
RUN make fit-sync-usb

# ── Stage 2: runtime ────────────────────────────────────────────────────────
FROM debian:trixie-slim

RUN apt-get update && apt-get install -y --no-install-recommends \
        libusb-1.0-0 \
        libcurl4t64 \
        libjsoncpp26 \
        libsqlite3-0 \
    && rm -rf /var/lib/apt/lists/*

COPY --from=builder /build/fit-sync-usb /usr/local/libexec/fit-sync/fit-sync-usb
COPY docker/entrypoint.sh /entrypoint.sh
RUN chmod +x /entrypoint.sh

# Persistent state and config are bind-mounted from the host at runtime.
# Declare them as mount points so Docker knows they are external.
VOLUME ["/var/lib/fit-sync", "/etc/fit-sync"]

ENTRYPOINT ["/entrypoint.sh"]
