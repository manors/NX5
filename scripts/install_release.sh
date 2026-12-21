#!/bin/bash
set -euo pipefail

# Standalone one-liner installer for pre-built NX5 HA Panel binaries
# (ha_panel + vdec_helper + dropbearmulti) from GitHub Releases.
# Works even on a fresh stock NX5 device without SSH (uses Telnet bootstrap).
#
# Usage:
#   bash -c "$(curl -fsSL https://raw.githubusercontent.com/manors/NX5/main/scripts/install_release.sh)" -- <target_ip> [latest|v0.0.1] [telnet_password]
#   ./scripts/install_release.sh --from-dir <dir> <target_ip> [telnet_password]

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]:-$0}")" 2>/dev/null && pwd || pwd)"
if [ -f "$SCRIPT_DIR/env.sh" ]; then
    . "$SCRIPT_DIR/env.sh"
    ensure_host_deps curl ssh python3 tar
else
    NX5_HOST="${NX5_HOST:-}"
    NX5_TELNET_PASS="${NX5_TELNET_PASS:-123456}"
    for _cmd in curl ssh python3 tar; do
        command -v "$_cmd" >/dev/null 2>&1 || { echo "Error: '$_cmd' is required." >&2; exit 1; }
    done
fi

FROM_DIR=""
if [ "${1:-}" = "--from-dir" ]; then
    FROM_DIR="${2:?Missing directory after --from-dir}"
    shift 2
fi

HOST="${1:-${NX5_HOST:?Usage: $0 <target_ip> [latest|v0.0.1] [telnet_password]}}"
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
    if [ "$TAG" = "latest" ]; then
        LATEST_URL="$(curl -fsSLI -o /dev/null -w '%{url_effective}' "https://github.com/$REPO/releases/latest")"
        TAG="${LATEST_URL##*/}"
    fi
    VERSION="${TAG#v}"
    TAR_NAME="nx5-ha-panel-${VERSION}.tar.gz"
    TAR_URL="https://github.com/$REPO/releases/download/$TAG/$TAR_NAME"
    echo "[1/4] Downloading $TAR_NAME ($TAG) from $REPO..."
    curl -fSL -o "$WORK_DIR/$TAR_NAME" "$TAR_URL"
    tar -xzf "$WORK_DIR/$TAR_NAME" -C "$WORK_DIR"
    BIN_DIR="$WORK_DIR/nx5-ha-panel-${VERSION}"
fi

[ -f "$BIN_DIR/ha_panel" ] || { echo "Error: $BIN_DIR/ha_panel not found" >&2; exit 1; }
chmod +x "$BIN_DIR/ha_panel"
[ -f "$BIN_DIR/vdec_helper" ] && chmod +x "$BIN_DIR/vdec_helper"

bootstrap_ssh_via_telnet() {
    local dropbear_bin=""
    if [ -f "$BIN_DIR/dropbearmulti" ]; then
        dropbear_bin="$BIN_DIR/dropbearmulti"
    elif [ -f "$BIN_DIR/out/dropbearmulti" ]; then
        dropbear_bin="$BIN_DIR/out/dropbearmulti"
    else
        echo "Error: dropbearmulti not found in $BIN_DIR" >&2
        exit 1
    fi

    local pubkey_file=""
    for k in "$HOME/.ssh/id_ed25519.pub" "$HOME/.ssh/id_rsa.pub"; do
        [ -f "$k" ] && { pubkey_file="$k"; break; }
    done
    if [ -z "$pubkey_file" ]; then
        mkdir -p "$HOME/.ssh" && chmod 700 "$HOME/.ssh"
        ssh-keygen -t ed25519 -N "" -f "$HOME/.ssh/id_ed25519" >/dev/null
        pubkey_file="$HOME/.ssh/id_ed25519.pub"
    fi
    local pubkey_line
    pubkey_line="$(tr -d '\r\n' < "$pubkey_file")"

    python3 - "$HOST" "$TELNET_PASS" "$dropbear_bin" "$pubkey_line" << 'PYEOF'
import gzip, hashlib, os, socket, sys, time

host, password, src_path, pubkey = sys.argv[1:5]

class RawTelnet:
    def __init__(self, host, port=23, timeout=10):
        self.sock = socket.create_connection((host, port), timeout=timeout)
        self.sock.settimeout(timeout)
        self.buf = bytearray()

    def _read_some(self):
        data = self.sock.recv(4096)
        if not data:
            return False
        out = bytearray()
        i = 0
        while i < len(data):
            if data[i] == 255 and i + 2 < len(data):  # IAC
                cmd, opt = data[i + 1], data[i + 2]
                if cmd in (251, 252):  # WILL/WONT -> DONT
                    self.sock.sendall(bytes([255, 254, opt]))
                elif cmd in (253, 254):  # DO/DONT -> WONT
                    self.sock.sendall(bytes([255, 252, opt]))
                i += 3
            else:
                out.append(data[i])
                i += 1
        self.buf.extend(out)
        return True

    def read_until(self, token, timeout=10):
        end = time.time() + timeout
        while time.time() < end:
            idx = self.buf.find(token)
            if idx != -1:
                pos = idx + len(token)
                res = bytes(self.buf[:pos])
                del self.buf[:pos]
                return res
            self.sock.settimeout(max(0.1, end - time.time()))
            if not self._read_some():
                break
        raise RuntimeError(f"Timeout waiting for {token!r}; got {bytes(self.buf[-200:])!r}")

    def cmd(self, s, timeout=20):
        self.sock.sendall(s.encode() + b"\n")
        return self.read_until(b"# ", timeout=timeout).decode(errors="replace")

    def close(self):
        self.sock.close()

with open(src_path, "rb") as f:
    raw = f.read()
expected_md5 = hashlib.md5(raw).hexdigest()
gz = gzip.compress(raw, compresslevel=9)

tn = RawTelnet(host)
tn.read_until(b"login:", timeout=8)
tn.sock.sendall(b"root\r\n")
tn.read_until(b"Password:", timeout=8)
tn.sock.sendall(password.encode() + b"\r\n")
tn.read_until(b"# ", timeout=8)

tmp_gz = f"/tmp/db_{os.getpid()}.gz"
tn.cmd(f"stty -echo; mkdir -p /tmp/dropbear/etc /tmp/root_home/.ssh; chmod 700 /tmp/root_home /tmp/root_home/.ssh; rm -f {tmp_gz}")
chunk_size = 128
for i in range(0, len(gz), chunk_size):
    escaped = "".join(f"\\x{b:02x}" for b in gz[i : i + chunk_size])
    tn.cmd(f"printf '{escaped}' >> {tmp_gz}")
out = tn.cmd(f"gzip -d -c {tmp_gz} > /tmp/dropbear/dropbearmulti && rm -f {tmp_gz} && chmod 755 /tmp/dropbear/dropbearmulti && md5sum /tmp/dropbear/dropbearmulti", timeout=30)
if expected_md5 not in out:
    raise RuntimeError(f"MD5 mismatch for dropbearmulti: {out}")

cmds = [
    "for app in dropbear dbclient dropbearkey dropbearconvert scp; do ln -sf /tmp/dropbear/dropbearmulti /tmp/dropbear/$app; done",
    "[ -f /tmp/dropbear/etc/dropbear_ed25519_host_key ] || /tmp/dropbear/dropbearkey -t ed25519 -f /tmp/dropbear/etc/dropbear_ed25519_host_key",
    "[ -f /tmp/dropbear/etc/dropbear_rsa_host_key ] || /tmp/dropbear/dropbearkey -t rsa -f /tmp/dropbear/etc/dropbear_rsa_host_key",
    "mount | grep -q ' /root ' || mount --bind /tmp/root_home /root",
    "printf 'NOTICE: /root is mounted on tmpfs (/tmp/root_home) and is NOT persistent.\\nFor permanent changes, edit /data/root/ directly.\\n' > /tmp/root_home/README_NOT_PERSISTENT.txt",
    "rm -f /nohup.out && ln -sf /tmp/nohup.out /nohup.out",
    "rm -rf /etc/dropbear && ln -sf /tmp/dropbear/etc /etc/dropbear",
    "printf '#!/bin/sh\n/tmp/dropbear/dropbear -p 22 -r /tmp/dropbear/etc/dropbear_ed25519_host_key -r /tmp/dropbear/etc/dropbear_rsa_host_key -P /tmp/dropbear.pid\n' > /tmp/dropbear/start_dropbear.sh && chmod 755 /tmp/dropbear/start_dropbear.sh",
    f"grep -qF '{pubkey}' /root/.ssh/authorized_keys 2>/dev/null || echo '{pubkey}' >> /root/.ssh/authorized_keys && chmod 600 /root/.ssh/authorized_keys",
    "killall dropbear 2>/dev/null; /tmp/dropbear/start_dropbear.sh; sleep 1",
]
for c in cmds:
    tn.cmd(c, timeout=25)
tn.close()
print("Temporary Dropbear SSH started via Telnet.")
PYEOF
}

echo "[2/4] Checking SSH access on $HOST..."
if ! ssh $SSH_OPTS "root@$HOST" "true" 2>/dev/null; then
    echo "SSH not active yet, bootstrapping temporary Dropbear SSH via Telnet..."
    bootstrap_ssh_via_telnet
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
