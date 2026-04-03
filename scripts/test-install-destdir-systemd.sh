#!/usr/bin/env bash

set -euo pipefail

repo_root=$(cd "$(dirname "$0")/.." && pwd)
src_dir="$repo_root/src"
destdir=$(mktemp -d)
stubdir=$(mktemp -d)

cleanup() {
    rm -rf "$destdir" "$stubdir"
}
trap cleanup EXIT

cat > "$stubdir/systemctl" <<'EOF'
#!/usr/bin/env bash
echo "systemctl $*" >> "$STUB_LOG"
exit 0
EOF

cat > "$stubdir/udevadm" <<'EOF'
#!/usr/bin/env bash
echo "udevadm $*" >> "$STUB_LOG"
exit 0
EOF

chmod +x "$stubdir/systemctl" "$stubdir/udevadm"

stub_log="$stubdir/post-install.log"
touch "$stub_log"

PATH="$stubdir:$PATH" STUB_LOG="$stub_log" make -C "$src_dir" install DESTDIR="$destdir"

test -d "$destdir/etc/systemd/system"
test -f "$destdir/etc/systemd/system/fit-sync-usb.service"
test ! -s "$stub_log"