#!/bin/sh
# Shared target NX5 connection settings & dependency helpers.
# Edit NX5_HOST here, or override via environment variable / CLI argument.
NX5_HOST="${NX5_HOST:-192.168.1.100}"
NX5_TELNET_USER="${NX5_TELNET_USER:-root}"
NX5_TELNET_PASS="${NX5_TELNET_PASS:-123456}"

# Auto-install missing host CLI tools via apt-get (if available)
ensure_host_deps() {
    _missing_pkgs=""
    for _cmd in "$@"; do
        if ! command -v "$_cmd" >/dev/null 2>&1; then
            case "$_cmd" in
                ssh) _missing_pkgs="$_missing_pkgs openssh-client" ;;
                arm-linux-gnueabi-gcc) _missing_pkgs="$_missing_pkgs gcc-arm-linux-gnueabi" ;;
                *)   _missing_pkgs="$_missing_pkgs $_cmd" ;;
            esac
        fi
    done
    [ -z "$_missing_pkgs" ] && return 0

    echo "Missing host tools:$_missing_pkgs"
    if command -v apt-get >/dev/null 2>&1; then
        echo "Installing missing packages via apt-get:$_missing_pkgs"
        if [ "$(id -u)" -eq 0 ]; then
            apt-get update && apt-get install -y $_missing_pkgs
        elif command -v sudo >/dev/null 2>&1; then
            sudo apt-get update && sudo apt-get install -y $_missing_pkgs
        else
            echo "Error: need root/sudo to install$_missing_pkgs" >&2
            return 1
        fi
    else
        echo "Error: please install missing tools manually:$_missing_pkgs" >&2
        return 1
    fi
}

# Ensure Python telnetlib is available (Python 3.13+ removed it from stdlib)
ensure_python_telnet() {
    _root_dir="$(cd "$(dirname "$0")/.." && pwd)"
    _pylibs="${DEPS_DIR:-$_root_dir/.deps}/pylibs"
    if [ -d "$_pylibs" ]; then
        export PYTHONPATH="$_pylibs${PYTHONPATH:+:$PYTHONPATH}"
    fi
    if python3 -c "import telnetlib" >/dev/null 2>&1; then
        return 0
    fi
    echo "Python 'telnetlib' not found (Python 3.13+), installing standard-telnetlib into $_pylibs ..."
    mkdir -p "$_pylibs"
    if ! python3 -m pip --version >/dev/null 2>&1; then
        ensure_host_deps python3-pip
    fi
    python3 -m pip install --no-cache-dir --target "$_pylibs" standard-telnetlib
    export PYTHONPATH="$_pylibs${PYTHONPATH:+:$PYTHONPATH}"
}
