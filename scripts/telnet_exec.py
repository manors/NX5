#!/usr/bin/env python3
"""Execute shell commands on the target NX5 device over Telnet."""

import argparse
import os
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
    parser = argparse.ArgumentParser(description="Run commands on NX5 over Telnet")
    parser.add_argument("--host", default=default_host(), help="Target device IP (default: NX5_HOST in env.sh)")
    parser.add_argument("--user", default=os.environ.get("NX5_TELNET_USER", "root"), help="Telnet username")
    parser.add_argument("--password", default=os.environ.get("NX5_TELNET_PASS", "123456"), help="Telnet password")
    parser.add_argument("--timeout", type=int, default=25, help="Per-command timeout in seconds (default: 25)")
    parser.add_argument("--stdin", action="store_true", help="Read one command per line from stdin")
    parser.add_argument("cmds", nargs="*", help="Commands to execute in sequence")
    args = parser.parse_args()

    if not args.host:
        parser.error("--host is required (or set NX5_HOST in scripts/env.sh)")

    cmds = list(args.cmds)
    if args.stdin:
        cmds.extend(line.rstrip("\r\n") for line in sys.stdin if line.strip())
    if not cmds:
        parser.error("Provide at least one command or --stdin")

    tn = telnetlib.Telnet(args.host, 23, timeout=10)
    tn.read_until(b"login:", timeout=8)
    tn.write(args.user.encode() + b"\r\n")
    tn.read_until(b"Password:", timeout=8)
    tn.write(args.password.encode() + b"\r\n")
    tn.expect([b"# "], timeout=8)
    time.sleep(0.2)
    tn.read_very_eager()

    for cmd in cmds:
        tn.write(cmd.encode() + b"\n")
        idx, _, out = tn.expect([b"# "], timeout=args.timeout)
        if idx == -1:
            raise RuntimeError(f"Timeout waiting for prompt after: {cmd[:80]}")
        text = out.decode(errors="replace").strip()
        if text:
            print(text)

    tn.close()


if __name__ == "__main__":
    main()
