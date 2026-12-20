#!/usr/bin/env python3
"""Reliably upload a binary file to a constrained embedded device over Telnet."""

import argparse
import gzip
import hashlib
import os
import posixpath
import subprocess
import sys
import time

_ROOT_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
_PYLIBS = os.path.join(os.environ.get("DEPS_DIR", os.path.join(_ROOT_DIR, ".deps")), "pylibs")
if os.path.isdir(_PYLIBS) and _PYLIBS not in sys.path:
    sys.path.insert(0, _PYLIBS)

try:
    import telnetlib
except ImportError:
    print(f"Installing standard-telnetlib into {_PYLIBS} ...")
    os.makedirs(_PYLIBS, exist_ok=True)
    subprocess.check_call([sys.executable, "-m", "pip", "install", "--no-cache-dir", "--target", _PYLIBS, "standard-telnetlib"])
    if _PYLIBS not in sys.path:
        sys.path.insert(0, _PYLIBS)
    import telnetlib


def send_cmd(tn: telnetlib.Telnet, cmd: str, timeout: int = 15) -> str:
    tn.write(cmd.encode() + b"\n")
    idx, _, out = tn.expect([b"# "], timeout=timeout)
    if idx == -1:
        raise RuntimeError(f"Timeout waiting for prompt after: {cmd[:60]}... Got: {out[-200:]}")
    return out.decode(errors="replace")


def default_host() -> str:
    if os.environ.get("NX5_HOST"):
        return os.environ["NX5_HOST"]
    env_path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "env.sh")
    if os.path.isfile(env_path):
        with open(env_path, "r", encoding="utf-8") as f:
            for line in f:
                if "NX5_HOST=" in line and not line.lstrip().startswith("#"):
                    val = line.split("NX5_HOST=", 1)[1].strip().strip('"').strip("'")
                    if val.startswith("${NX5_HOST:-") and val.endswith("}"):
                        val = val[len("${NX5_HOST:-"):-1]
                    if val:
                        return val
    return ""


def main() -> None:
    parser = argparse.ArgumentParser(description="Upload a binary file over Telnet with MD5 verification")
    parser.add_argument("--host", default=default_host(), help="Target device IP (default: NX5_HOST in env.sh)")
    parser.add_argument("--user", default=os.environ.get("NX5_TELNET_USER", "root"), help="Telnet username")
    parser.add_argument("--password", default=os.environ.get("NX5_TELNET_PASS", "123456"), help="Telnet password")
    parser.add_argument("--src", required=True, help="Local source file path")
    parser.add_argument("--dst", required=True, help="Remote destination file path")
    parser.add_argument("--mode", default="755", help="Remote chmod mode (default: 755)")
    args = parser.parse_args()
    if not args.host:
        parser.error("--host is required (or set NX5_HOST in scripts/env.sh)")

    with open(args.src, "rb") as f:
        raw = f.read()
    expected_md5 = hashlib.md5(raw).hexdigest()
    gz = gzip.compress(raw, compresslevel=9)
    print(f"File: {args.src} ({len(raw)} bytes, gzip: {len(gz)} bytes, md5: {expected_md5})")

    tn = telnetlib.Telnet(args.host, 23, timeout=10)
    tn.read_until(b"login:", timeout=8)
    tn.write(args.user.encode() + b"\r\n")
    tn.read_until(b"Password:", timeout=8)
    tn.write(args.password.encode() + b"\r\n")
    tn.expect([b"# "], timeout=8)
    time.sleep(0.2)
    tn.read_very_eager()

    dst_dir = posixpath.dirname(args.dst)
    tmp_gz = f"/tmp/upload_{os.getpid()}.gz"
    send_cmd(tn, f"stty -echo; mkdir -p {dst_dir}; rm -f {tmp_gz}")

    chunk_size = 128
    total = len(gz)
    for i in range(0, total, chunk_size):
        chunk = gz[i : i + chunk_size]
        escaped = "".join(f"\\x{b:02x}" for b in chunk)
        send_cmd(tn, f"printf '{escaped}' >> {tmp_gz}")
        if (i // chunk_size) % 200 == 0:
            print(f"Uploaded {min(i + chunk_size, total)}/{total} bytes")

    out = send_cmd(
        tn,
        f"gzip -d -c {tmp_gz} > {args.dst} && rm -f {tmp_gz} && chmod {args.mode} {args.dst} && md5sum {args.dst}",
        timeout=30,
    )
    if expected_md5 not in out:
        raise RuntimeError(f"MD5 mismatch! Expected {expected_md5}, got: {out}")

    print(f"Uploaded and verified: {args.dst} ({expected_md5})")
    tn.close()


if __name__ == "__main__":
    main()
