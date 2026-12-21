#!/bin/bash
set -euo pipefail

# Build ha_panel statically (downloading toolchain/LVGL if missing),
# deploy to /data/bin/ha_panel, and start it (non-persistent).
#
# Usage: ./scripts/deploy_panel.sh [target_ip]

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
[ -f "$SCRIPT_DIR/env.sh" ] && . "$SCRIPT_DIR/env.sh"
ensure_host_deps curl tar make ssh

HOST="${1:-${NX5_HOST:?Set NX5_HOST in scripts/env.sh or pass as arg 1}}"
SSH_OPTS="-o BatchMode=yes -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null"

ROOT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
PANEL_DIR="$ROOT_DIR/ha_panel"
DEPS_DIR="${DEPS_DIR:-$ROOT_DIR/.deps}"

LVGL_VER="${LVGL_VER:-9.2.2}"
TOOLCHAIN_DIR="$DEPS_DIR/arm-linux-musleabi-cross"
LVGL_DIR="$DEPS_DIR/lvgl-$LVGL_VER"

if [ ! -d "$TOOLCHAIN_DIR" ] && [ -n "${TOOLCHAIN:-}" ] && [ -d "${TOOLCHAIN%/bin}" ]; then
    TOOLCHAIN_DIR="${TOOLCHAIN%/bin}"
fi

mkdir -p "$DEPS_DIR"
GCC_BIN="$(find "$DEPS_DIR" -maxdepth 4 -type f -name 'arm-*-linux-musleabi-gcc' 2>/dev/null | head -n1 || true)"
if [ -z "$GCC_BIN" ] && [ -x "$TOOLCHAIN_DIR/bin/arm-linux-musleabi-gcc" ]; then
    GCC_BIN="$TOOLCHAIN_DIR/bin/arm-linux-musleabi-gcc"
fi
if [ -z "$GCC_BIN" ]; then
    echo "Downloading arm-unknown-linux-musleabi toolchain from GitHub..."
    curl -fSL -o "$DEPS_DIR/arm-unknown-linux-musleabi.tar.xz" "https://github.com/cross-tools/musl-cross/releases/latest/download/arm-unknown-linux-musleabi.tar.xz"
    tar -xf "$DEPS_DIR/arm-unknown-linux-musleabi.tar.xz" -C "$DEPS_DIR"
    rm -f "$DEPS_DIR/arm-unknown-linux-musleabi.tar.xz"
    GCC_BIN="$(find "$DEPS_DIR" -maxdepth 4 -type f -name 'arm-*-linux-musleabi-gcc' | head -n1)"
fi
STRIP_BIN="${GCC_BIN%-gcc}-strip"

if [ ! -d "$LVGL_DIR" ]; then
    echo "Downloading LVGL v$LVGL_VER..."
    curl -fSL -o "$DEPS_DIR/lvgl-$LVGL_VER.tar.gz" "https://github.com/lvgl/lvgl/archive/refs/tags/v$LVGL_VER.tar.gz"
    tar -xf "$DEPS_DIR/lvgl-$LVGL_VER.tar.gz" -C "$DEPS_DIR"
fi

echo "[1/3] Building ha_panel and vdec_helper..."
make -C "$PANEL_DIR" -j"$(nproc)" \
    CC="$GCC_BIN" \
    STRIP="$STRIP_BIN" \
    LVGL_DIR="$LVGL_DIR"

if ! command -v arm-linux-gnueabi-gcc >/dev/null 2>&1; then
    if [ -x "$PANEL_DIR/vdec_helper" ]; then
        echo "Note: arm-linux-gnueabi-gcc not found; using existing ha_panel/vdec_helper."
    else
        ensure_host_deps arm-linux-gnueabi-gcc
    fi
fi
if command -v arm-linux-gnueabi-gcc >/dev/null 2>&1; then
    make -C "$PANEL_DIR" vdec_helper
fi

echo "[2/3] Stopping stock UI (if running) and deploying binaries to $HOST:/data/bin/ ..."
if [ -f "$DEPS_DIR/mdi/mdi.ttf" ]; then
    ssh $SSH_OPTS "root@$HOST" "mkdir -p /data/etc && [ -f /data/etc/mdi.ttf ] || cat > /data/etc/mdi.ttf" < "$DEPS_DIR/mdi/mdi.ttf"
fi
ssh $SSH_OPTS "root@$HOST" '
    pidof feeddog >/dev/null || /system/user/bin/feeddog </dev/null >/dev/null 2>&1 &
    killall -9 aciga_ult_dg aciga_guardian ota_module aciga_lvgl aciga_client \
        aciga_automation aciga_child_dev aciga_adaptor aciga_yeelight \
        aciga_calllift aciga_z3gateway aciga_devinfo aciga_broker mgw_bt 2>/dev/null || true
    killall ha_panel 2>/dev/null || true
    sleep 1
    killall -9 ha_panel vdec_helper 2>/dev/null || true
    # Stock aciga_* spawns udhcpc without O_CLOEXEC, leaking /dev/gl_ioctrl fd
    if ls -l /proc/[0-9]*/fd/* 2>/dev/null | grep -q "/dev/gl_ioctrl"; then
        killall udhcpc 2>/dev/null || true
        udhcpc -i wlan0 -b
    fi
    sleep 1
    mkdir -p /data/bin && rm -f /data/bin/ha_panel && cat > /data/bin/ha_panel && chmod 755 /data/bin/ha_panel
' < "$PANEL_DIR/ha_panel"

if [ -f "$PANEL_DIR/vdec_helper" ]; then
    ssh $SSH_OPTS "root@$HOST" "rm -f /data/bin/vdec_helper && cat > /data/bin/vdec_helper && chmod 755 /data/bin/vdec_helper" < "$PANEL_DIR/vdec_helper"
fi

echo "[3/3] Starting ha_panel on $HOST ..."
ssh $SSH_OPTS "root@$HOST" "/data/bin/ha_panel </dev/null >/tmp/ha_panel.log 2>&1 & sleep 2; ps | grep ha_panel | grep -v grep"

echo "Done."
