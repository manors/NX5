#!/bin/bash
set -euo pipefail

# Build ha_panel statically (downloading toolchain/LVGL if missing) and deploy to NX5.
# Usage: ./scripts/build_and_deploy_panel.sh [target_ip]

HOST="${1:-192.168.1.100}"
SSH_OPTS="-o BatchMode=yes -o StrictHostKeyChecking=no"

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
ROOT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
PANEL_DIR="$ROOT_DIR/ha_panel"
DEPS_DIR="${DEPS_DIR:-$ROOT_DIR/.deps}"

LVGL_VER="${LVGL_VER:-9.2.2}"
TOOLCHAIN_DIR="$DEPS_DIR/arm-linux-musleabi-cross"
LVGL_DIR="$DEPS_DIR/lvgl-$LVGL_VER"

# Allow overriding with pre-existing toolchain/LVGL directories
if [ ! -d "$TOOLCHAIN_DIR" ] && [ -n "${TOOLCHAIN:-}" ] && [ -d "${TOOLCHAIN%/bin}" ]; then
    TOOLCHAIN_DIR="${TOOLCHAIN%/bin}"
fi

mkdir -p "$DEPS_DIR"
if [ ! -x "$TOOLCHAIN_DIR/bin/arm-linux-musleabi-gcc" ]; then
    echo "Downloading arm-linux-musleabi-cross toolchain..."
    curl -fSL -o "$DEPS_DIR/arm-linux-musleabi-cross.tgz" "https://musl.cc/arm-linux-musleabi-cross.tgz"
    tar -xf "$DEPS_DIR/arm-linux-musleabi-cross.tgz" -C "$DEPS_DIR"
fi

if [ ! -d "$LVGL_DIR" ]; then
    echo "Downloading LVGL v$LVGL_VER..."
    curl -fSL -o "$DEPS_DIR/lvgl-$LVGL_VER.tar.gz" "https://github.com/lvgl/lvgl/archive/refs/tags/v$LVGL_VER.tar.gz"
    tar -xf "$DEPS_DIR/lvgl-$LVGL_VER.tar.gz" -C "$DEPS_DIR"
fi

echo "[1/3] Building ha_panel..."
make -C "$PANEL_DIR" -j"$(nproc)" \
    TOOLCHAIN="$TOOLCHAIN_DIR/bin" \
    LVGL_DIR="$LVGL_DIR"

echo "[2/3] Deploying ha_panel to $HOST:/data/bin/ha_panel ..."
ssh $SSH_OPTS "root@$HOST" "killall -9 ha_panel 2>/dev/null || true; sleep 1; mkdir -p /data/bin && cat > /data/bin/ha_panel && chmod 755 /data/bin/ha_panel" < "$PANEL_DIR/ha_panel"

echo "[3/3] Starting ha_panel on $HOST ..."
ssh $SSH_OPTS "root@$HOST" "/data/bin/ha_panel </dev/null >/tmp/ha_panel.log 2>&1 & sleep 2; ps | grep ha_panel | grep -v grep"

echo "Done."
