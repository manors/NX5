#!/usr/bin/env python3
"""Deploy statically compiled dropbearmulti to the NX5 device over Telnet."""

import argparse
import gzip
import hashlib
import os
import telnetlib
import time


def send_cmd(tn: telnetlib.Telnet, cmd: str, timeout: int = 15) -> str:
    tn.write(cmd.encode() + b"\n")
    idx, _, out = tn.expect([b"# "], timeout=timeout)
    if idx == -1:
        raise RuntimeError(f"Timeout waiting for prompt after: {cmd[:60]}... Got: {out[-200:]}")
    return out.decode(errors="replace")


def main() -> None:
    parser = argparse.ArgumentParser(description="Deploy Dropbear to NX5 over Telnet")
    parser.add_argument("--host", default="192.168.1.100", help="Target device IP")
    parser.add_argument("--user", default="root", help="Telnet username")
    parser.add_argument("--password", default="123456", help="Telnet password")
    parser.add_argument("--bin", default="out/dropbearmulti", help="Path to dropbearmulti binary")
    parser.add_argument("--pubkey", default=os.path.expanduser("~/.ssh/id_rsa.pub"), help="Optional SSH public key to install")
    args = parser.parse_args()

    with open(args.bin, "rb") as f:
        raw = f.read()
    expected_md5 = hashlib.md5(raw).hexdigest()
    gz = gzip.compress(raw, compresslevel=9)
    print(f"Binary: {len(raw)} bytes, Gzip: {len(gz)} bytes, MD5: {expected_md5}")

    tn = telnetlib.Telnet(args.host, 23, timeout=10)
    tn.read_until(b"login:", timeout=8)
    tn.write(args.user.encode() + b"\r\n")
    tn.read_until(b"Password:", timeout=8)
    tn.write(args.password.encode() + b"\r\n")
    tn.expect([b"# "], timeout=8)
    time.sleep(0.2)
    tn.read_very_eager()

    # Disable echo so 128-byte chunked printf lines do not overflow PTY line buffer
    send_cmd(tn, "stty -echo; mkdir -p /data/dropbear/etc; rm -f /tmp/db.gz")

    chunk_size = 128
    total = len(gz)
    for i in range(0, total, chunk_size):
        chunk = gz[i : i + chunk_size]
        escaped = "".join(f"\\x{b:02x}" for b in chunk)
        send_cmd(tn, f"printf '{escaped}' >> /tmp/db.gz")
        if (i // chunk_size) % 200 == 0:
            print(f"Uploaded {min(i + chunk_size, total)}/{total} bytes")

    out = send_cmd(
        tn,
        "gzip -d -c /tmp/db.gz > /data/dropbear/dropbearmulti && rm -f /tmp/db.gz && md5sum /data/dropbear/dropbearmulti",
        timeout=20,
    )
    if expected_md5 not in out:
        raise RuntimeError(f"MD5 mismatch! Expected {expected_md5}, got: {out}")
    print("MD5 verified:", expected_md5)

    setup_cmds = [
        "chmod 755 /data/dropbear/dropbearmulti",
        "for app in dropbear dbclient dropbearkey dropbearconvert scp; do ln -sf /data/dropbear/dropbearmulti /data/dropbear/$app; done",
        "[ -f /data/dropbear/etc/dropbear_ed25519_host_key ] || /data/dropbear/dropbearkey -t ed25519 -f /data/dropbear/etc/dropbear_ed25519_host_key",
        "[ -f /data/dropbear/etc/dropbear_rsa_host_key ] || /data/dropbear/dropbearkey -t rsa -f /data/dropbear/etc/dropbear_rsa_host_key",
        "mkdir -p /data/root/.ssh && chmod 700 /data/root /data/root/.ssh",
        "mount | grep -q ' /root ' || mount --bind /data/root /root",
        "rm -f /nohup.out && ln -sf /tmp/nohup.out /nohup.out",
        "rm -rf /etc/dropbear && ln -sf /data/dropbear/etc /etc/dropbear",
        "printf '#!/bin/sh\\n/data/dropbear/dropbear -p 22 -r /data/dropbear/etc/dropbear_ed25519_host_key -r /data/dropbear/etc/dropbear_rsa_host_key -P /tmp/dropbear.pid\\n' > /data/dropbear/start_dropbear.sh",
        "chmod 755 /data/dropbear/start_dropbear.sh",
        "mkdir -p /data/bin && touch /data/bin/data_app.sh",
        "printf '#!/bin/sh\\nmkdir -p /data/root/.ssh\\nchmod 700 /data/root /data/root/.ssh\\nchmod 600 /data/root/.ssh/authorized_keys 2>/dev/null\\nmount --bind /data/root /root\\nrm -f /nohup.out && ln -sf /tmp/nohup.out /nohup.out\\nrm -rf /etc/dropbear && ln -sf /data/dropbear/etc /etc/dropbear\\n/data/dropbear/start_dropbear.sh\\n(sleep 10; chmod 700 /data/root /data/root/.ssh; chmod 600 /data/root/.ssh/authorized_keys 2>/dev/null) &\\n' > /data/bin/start_app.sh",
        "chmod 755 /data/bin/start_app.sh",
        "killall dropbear 2>/dev/null; /data/dropbear/start_dropbear.sh",
    ]
    for c in setup_cmds:
        send_cmd(tn, c, timeout=30)

    if args.pubkey and os.path.isfile(args.pubkey):
        with open(args.pubkey, "r", encoding="utf-8") as f:
            pub = f.read().strip()
        send_cmd(
            tn,
            f"grep -qF '{pub}' /root/.ssh/authorized_keys 2>/dev/null || echo '{pub}' >> /root/.ssh/authorized_keys && chmod 600 /root/.ssh/authorized_keys",
        )
        print(f"Installed public key from {args.pubkey}")

    print(send_cmd(tn, "sleep 1 && ps | grep dropbear | grep -v grep"))
    tn.close()


if __name__ == "__main__":
    main()
