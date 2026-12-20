#!/bin/bash
set -euo pipefail

# Non-persistent first-time setup for a stock NX5 device:
#   1. Deploy and start temporary Dropbear SSH (/tmp/dropbear) via deploy_ssh.sh
#   2. Upload CA root certificates (/data/etc/ca-certificates.crt)
#   3. Stop stock UI, build, deploy, and launch ha_panel via deploy_panel.sh
#
# Everything remains non-persistent. Once ha_panel is up, use Settings -> System
# on the screen to either "Persistent Install" (persists Dropbear + ha_panel)
# or reboot to return to the stock UI.
#
# Usage: ./scripts/setup.sh [target_ip] [telnet_password]

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
[ -f "$SCRIPT_DIR/env.sh" ] && . "$SCRIPT_DIR/env.sh"
ensure_host_deps ssh

HOST="${1:-${NX5_HOST:?Set NX5_HOST in scripts/env.sh or pass as arg 1}}"
TELNET_PASS="${2:-${NX5_TELNET_PASS:-123456}}"
SSH_OPTS="-o BatchMode=yes -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null"

CA_FILE="${CA_FILE:-/etc/ssl/certs/ca-certificates.crt}"

echo "[1/3] Setting up temporary Dropbear SSH on $HOST..."
"$SCRIPT_DIR/deploy_ssh.sh" "$HOST" "$TELNET_PASS"

echo "[2/3] Installing CA certificates on $HOST..."
if [ -f "$CA_FILE" ]; then
    ssh $SSH_OPTS "root@$HOST" "mkdir -p /data/etc && cat > /data/etc/ca-certificates.crt && chmod 644 /data/etc/ca-certificates.crt" < "$CA_FILE"
else
    echo "Warning: $CA_FILE not found, skipping CA bundle upload."
fi

echo "[3/3] Building, deploying, and launching ha_panel..."
"$SCRIPT_DIR/deploy_panel.sh" "$HOST"

echo ""
echo "Setup complete (non-persistent mode)."
echo "  - ha_panel is running on $HOST."
echo "  - Open Settings -> System on the screen to choose:"
echo "      * Persistent Install (persist Dropbear + ha_panel autostart)"
echo "      * Restore Default UI (reboot returns to stock UI)"
