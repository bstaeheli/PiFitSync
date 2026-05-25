# syntax=docker/dockerfile:1
# ── Stage 1: build ──────────────────────────────────────────────────────────
FROM debian:trixie-slim AS builder

RUN apt-get update && apt-get install -y --no-install-recommends \
        build-essential \
        make \
        pkg-config \
        libcurl4-openssl-dev \
        libjsoncpp-dev \
        libsqlite3-dev \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /build
COPY src/ ./
RUN make garmin-endurain-importer

# ── Stage 2: runtime ────────────────────────────────────────────────────────
FROM debian:trixie-slim

RUN apt-get update && apt-get install -y --no-install-recommends \
        libcurl4t64 \
        libjsoncpp26 \
        libsqlite3-0 \
        gosu \
        jmtpfs \
        usbutils \
        python3 \
        python3-pip \
    && pip3 install --no-cache-dir --break-system-packages apprise==1.9.9 \
    && rm -rf /var/lib/apt/lists/*

COPY --from=builder /build/garmin-endurain-importer /usr/local/libexec/garmin-endurain-importer/garmin-endurain-importer
COPY docker/entrypoint.sh /entrypoint.sh
RUN chmod +x /entrypoint.sh

HEALTHCHECK --interval=60s --timeout=10s --start-period=30s --retries=3 \
  CMD test "$(( $(date +%s) - $(stat -c %Y /run/garmin-endurain-importer/loop-alive 2>/dev/null || echo 0) ))" -lt 90

ENTRYPOINT ["/entrypoint.sh"]
