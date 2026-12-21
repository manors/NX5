#!/bin/bash
set -euo pipefail

# Build (if missing), upload via upload.py, configure, and start Dropbear SSH
# temporarily in /tmp/dropbear on the NX5 device (non-persistent).
#
# Usage: ./scripts/deploy_ssh.sh [target_ip] [telnet_password]

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
[ -f "$SCRIPT_DIR/env.sh" ] && . "$SCRIPT_DIR/env.sh"
ensure_host_deps curl tar bzip2 make python3
ensure_python_telnet

HOST="${1:-${NX5_HOST:?Set NX5_HOST in scripts/env.sh or pass as arg 1}}"
TELNET_PASS="${2:-${NX5_TELNET_PASS:-123456}}"
PUBKEY_FILE="${PUBKEY_FILE:-$HOME/.ssh/id_rsa.pub}"

ROOT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
DEPS_DIR="${DEPS_DIR:-$ROOT_DIR/.deps}"
DROPBEAR_VER="${DROPBEAR_VER:-2024.85}"
WORK_DIR="$DEPS_DIR/dropbear-build"
TOOLCHAIN_DIR="$DEPS_DIR/arm-linux-musleabi-cross"
OUT_BIN="${DROPBEAR_BIN:-$ROOT_DIR/out/dropbearmulti}"

build_dropbear() {
    mkdir -p "$WORK_DIR" "$(dirname "$OUT_BIN")"
    if [ ! -x "$TOOLCHAIN_DIR/bin/arm-linux-musleabi-gcc" ]; then
        echo "Downloading arm-linux-musleabi-cross toolchain..."
        curl -fSL -o "$DEPS_DIR/arm-linux-musleabi-cross.tgz" "https://musl.cc/arm-linux-musleabi-cross.tgz"
        tar -xf "$DEPS_DIR/arm-linux-musleabi-cross.tgz" -C "$DEPS_DIR"
    fi
    if [ ! -f "$WORK_DIR/dropbear-${DROPBEAR_VER}.tar.bz2" ]; then
        echo "Downloading Dropbear ${DROPBEAR_VER}..."
        curl -fSL -o "$WORK_DIR/dropbear-${DROPBEAR_VER}.tar.bz2" \
            "https://matt.ucc.asn.au/dropbear/releases/dropbear-${DROPBEAR_VER}.tar.bz2"
    fi
    [ -d "$WORK_DIR/dropbear-${DROPBEAR_VER}" ] || tar -xf "$WORK_DIR/dropbear-${DROPBEAR_VER}.tar.bz2" -C "$WORK_DIR"

    export PATH="$TOOLCHAIN_DIR/bin:$PATH"
    (
        cd "$WORK_DIR/dropbear-${DROPBEAR_VER}"
        ./configure --host=arm-linux-musleabi --disable-zlib CC=arm-linux-musleabi-gcc LDFLAGS="-static" CFLAGS="-Os"
        make -j"$(nproc)" PROGRAMS="dropbear dbclient dropbearkey dropbearconvert scp" MULTI=1 SCPPROGRESS=1
        arm-linux-musleabi-strip dropbearmulti
        cp -f dropbearmulti "$OUT_BIN"
    )
    echo "Built: $OUT_BIN"
}

if [ ! -f "$OUT_BIN" ]; then
    echo "[1/3] Building dropbearmulti..."
    build_dropbear
else
    echo "[1/3] Using existing dropbearmulti: $OUT_BIN"
fi

echo "[2/3] Uploading dropbearmulti to $HOST:/tmp/dropbear/dropbearmulti via Telnet..."
python3 "$SCRIPT_DIR/upload.py" \
    --host "$HOST" \
    --password "$TELNET_PASS" \
    --src "$OUT_BIN" \
    --dst "/tmp/dropbear/dropbearmulti"

echo "[3/3] Configuring and starting temporary Dropbear SSH on $HOST..."
PUBKEY_LINE=""
if [ -f "$PUBKEY_FILE" ]; then
    PUBKEY_LINE="$(tr -d '\r\n' < "$PUBKEY_FILE")"
fi

CMDS=(
    "mkdir -p /tmp/dropbear/etc /tmp/root_home/.ssh && chmod 700 /tmp/root_home /tmp/root_home/.ssh"
    "printf 'NOTICE: /root is mounted on tmpfs (/tmp/root_home) and is NOT persistent.\nFor permanent changes, edit /data/root/ directly.\n' > /tmp/root_home/README_NOT_PERSISTENT.txt"
    "for app in dropbear dbclient dropbearkey dropbearconvert scp; do ln -sf /tmp/dropbear/dropbearmulti /tmp/dropbear/\$app; done"
    "[ -f /tmp/dropbear/etc/dropbear_ed25519_host_key ] || /tmp/dropbear/dropbearkey -t ed25519 -f /tmp/dropbear/etc/dropbear_ed25519_host_key"
    "[ -f /tmp/dropbear/etc/dropbear_rsa_host_key ] || /tmp/dropbear/dropbearkey -t rsa -f /tmp/dropbear/etc/dropbear_rsa_host_key"
    "mount | grep -q ' /root ' || mount --bind /tmp/root_home /root"
    "rm -f /nohup.out && ln -sf /tmp/nohup.out /nohup.out"
    "rm -rf /etc/dropbear && ln -sf /tmp/dropbear/etc /etc/dropbear"
    "printf '#!/bin/sh\n/tmp/dropbear/dropbear -p 22 -r /tmp/dropbear/etc/dropbear_ed25519_host_key -r /tmp/dropbear/etc/dropbear_rsa_host_key -P /tmp/dropbear.pid\n' > /tmp/dropbear/start_dropbear.sh && chmod 755 /tmp/dropbear/start_dropbear.sh"
    "killall dropbear 2>/dev/null; /tmp/dropbear/start_dropbear.sh"
)
if [ -n "$PUBKEY_LINE" ]; then
    CMDS+=("grep -qF '$PUBKEY_LINE' /root/.ssh/authorized_keys 2>/dev/null || echo '$PUBKEY_LINE' >> /root/.ssh/authorized_keys && chmod 600 /root/.ssh/authorized_keys")
fi
CMDS+=("sleep 1 && ps | grep dropbear | grep -v grep")

python3 "$SCRIPT_DIR/telnet_exec.py" \
    --host "$HOST" \
    --password "$TELNET_PASS" \
    "${CMDS[@]}"

echo "Temporary Dropbear SSH is ready on $HOST (non-persistent)."
