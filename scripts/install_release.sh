#!/bin/bash
set -euo pipefail

# Install pre-built ha_panel and vdec_helper binaries from GitHub Releases
# (or a local directory) onto an NX5 device without compiling locally.
#
# Usage:
#   ./scripts/install_release.sh <target_ip> [version_tag|latest] [telnet_password]
#   ./scripts/install_release.sh --from-dir <dir> <target_ip> [telnet_password]

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]:-$0}")" 2>/dev/null && pwd || pwd)"
if [ -f "$SCRIPT_DIR/env.sh" ]; then
    . "$SCRIPT_DIR/env.sh"
    ensure_host_deps curl ssh
else
    NX5_HOST="${NX5_HOST:-}"
    NX5_TELNET_PASS="${NX5_TELNET_PASS:-123456}"
    for _cmd in curl ssh; do
        command -v "$_cmd" >/dev/null 2>&1 || { echo "Error: '$_cmd' is required." >&2; exit 1; }
    done
fi

FROM_DIR=""
if [ "${1:-}" = "--from-dir" ]; then
    FROM_DIR="${2:?Missing directory after --from-dir}"
    shift 2
fi

HOST="${1:-${NX5_HOST:?Usage: $0 <target_ip> [version_tag|latest] [telnet_password]}}"
if [ -n "$FROM_DIR" ]; then
    TELNET_PASS="${2:-${NX5_TELNET_PASS:-123456}}"
    TAG="local"
else
    TAG="${2:-latest}"
    TELNET_PASS="${3:-${NX5_TELNET_PASS:-123456}}"
fi

REPO="${NX5_GITHUB_REPO:-manors/NX5}"
SSH_OPTS="-o BatchMode=yes -o ConnectTimeout=5 -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null"
CA_FILE="${CA_FILE:-/etc/ssl/certs/ca-certificates.crt}"

WORK_DIR=""
cleanup() {
    [ -n "$WORK_DIR" ] && rm -rf "$WORK_DIR"
}
trap cleanup EXIT

if [ -n "$FROM_DIR" ]; then
    BIN_DIR="$FROM_DIR"
else
    WORK_DIR="$(mktemp -d)"
    BIN_DIR="$WORK_DIR"
    if [ "$TAG" = "latest" ]; then
        BASE_URL="https://github.com/$REPO/releases/latest/download"
    else
        BASE_URL="https://github.com/$REPO/releases/download/$TAG"
    fi
    echo "[1/4] Downloading release binaries ($TAG) from $REPO..."
    curl -fSL -o "$BIN_DIR/ha_panel" "$BASE_URL/ha_panel"
    curl -fSL -o "$BIN_DIR/vdec_helper" "$BASE_URL/vdec_helper"
fi

[ -f "$BIN_DIR/ha_panel" ] || { echo "Error: $BIN_DIR/ha_panel not found" >&2; exit 1; }
chmod +x "$BIN_DIR/ha_panel"
[ -f "$BIN_DIR/vdec_helper" ] && chmod +x "$BIN_DIR/vdec_helper"

echo "[2/4] Checking SSH access on $HOST..."
if ! ssh $SSH_OPTS "root@$HOST" "true" 2>/dev/null; then
    if [ -x "$SCRIPT_DIR/deploy_ssh.sh" ]; then
        echo "SSH not active yet, deploying temporary Dropbear SSH via Telnet..."
        "$SCRIPT_DIR/deploy_ssh.sh" "$HOST" "$TELNET_PASS"
    else
        echo "Error: SSH is not active on $HOST and local scripts/deploy_ssh.sh was not found." >&2
        echo "Please clone the repo and run ./scripts/deploy_ssh.sh $HOST first, or enable SSH on the device." >&2
        exit 1
    fi
fi

echo "[3/4] Installing CA certificates and binaries to $HOST:/data/bin/ ..."
if [ -f "$CA_FILE" ]; then
    ssh $SSH_OPTS "root@$HOST" "mkdir -p /data/etc && cat > /data/etc/ca-certificates.crt && chmod 644 /data/etc/ca-certificates.crt" < "$CA_FILE"
fi

ssh $SSH_OPTS "root@$HOST" '
    pidof feeddog >/dev/null || /system/user/bin/feeddog </dev/null >/dev/null 2>&1 &
    killall -9 aciga_ult_dg aciga_guardian ota_module aciga_lvgl aciga_client \
        aciga_automation aciga_child_dev aciga_adaptor aciga_yeelight \
        aciga_calllift aciga_z3gateway aciga_devinfo aciga_broker mgw_bt 2>/dev/null || true
    killall ha_panel 2>/dev/null || true
    sleep 1
    killall -9 ha_panel vdec_helper 2>/dev/null || true
    if ls -l /proc/[0-9]*/fd/* 2>/dev/null | grep -q "/dev/gl_ioctrl"; then
        killall udhcpc 2>/dev/null || true
        udhcpc -i wlan0 -b
    fi
    sleep 1
    mkdir -p /data/bin && rm -f /data/bin/ha_panel && cat > /data/bin/ha_panel && chmod 755 /data/bin/ha_panel
' < "$BIN_DIR/ha_panel"

if [ -f "$BIN_DIR/vdec_helper" ]; then
    ssh $SSH_OPTS "root@$HOST" "rm -f /data/bin/vdec_helper && cat > /data/bin/vdec_helper && chmod 755 /data/bin/vdec_helper" < "$BIN_DIR/vdec_helper"
fi

echo "[4/4] Starting ha_panel on $HOST..."
ssh $SSH_OPTS "root@$HOST" "/data/bin/ha_panel </dev/null >/tmp/ha_panel.log 2>&1 & sleep 2; ps | grep ha_panel | grep -v grep"

echo ""
echo "Binary installation complete (non-persistent mode)."
echo "  - Open Settings -> System on the NX5 screen and tap 'Persistent Install' to enable autostart."
