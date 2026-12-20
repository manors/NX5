#!/bin/bash
set -euo pipefail

# Cross-compile Dropbear statically for ARMv7 (musl-eabi)
DROPBEAR_VER="${DROPBEAR_VER:-2024.85}"
WORK_DIR="${1:-$(pwd)/build_dropbear}"
OUT_DIR="$(pwd)/out"

mkdir -p "$WORK_DIR" "$OUT_DIR"
cd "$WORK_DIR"

if [ ! -f "dropbear-${DROPBEAR_VER}.tar.bz2" ]; then
    curl -fSL -o "dropbear-${DROPBEAR_VER}.tar.bz2" \
        "https://matt.ucc.asn.au/dropbear/releases/dropbear-${DROPBEAR_VER}.tar.bz2"
fi

if [ ! -f "arm-linux-musleabi-cross.tgz" ]; then
    curl -fSL -o "arm-linux-musleabi-cross.tgz" \
        "https://musl.cc/arm-linux-musleabi-cross.tgz"
fi

[ -d "arm-linux-musleabi-cross" ] || tar -xf arm-linux-musleabi-cross.tgz
[ -d "dropbear-${DROPBEAR_VER}" ] || tar -xf "dropbear-${DROPBEAR_VER}.tar.bz2"

export PATH="$WORK_DIR/arm-linux-musleabi-cross/bin:$PATH"

cd "dropbear-${DROPBEAR_VER}"
./configure \
    --host=arm-linux-musleabi \
    --disable-zlib \
    CC=arm-linux-musleabi-gcc \
    LDFLAGS="-static" \
    CFLAGS="-Os"

make -j"$(nproc)" \
    PROGRAMS="dropbear dbclient dropbearkey dropbearconvert scp" \
    MULTI=1 \
    SCPPROGRESS=1

arm-linux-musleabi-strip dropbearmulti
cp -f dropbearmulti "$OUT_DIR/dropbearmulti"

echo "Built: $OUT_DIR/dropbearmulti"
ls -lh "$OUT_DIR/dropbearmulti"
file "$OUT_DIR/dropbearmulti"
