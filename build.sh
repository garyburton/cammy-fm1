#!/usr/bin/env bash
# Build Cammy for the FM-1 (device), host simulator, or browser.
#   ./build.sh                 device package: app/build/cammy.fwsc
#   ./build.sh --host          host simulator
#   ./build.sh --web           browser emulator
#   ./build.sh --release 0.1   release package
#   ./build.sh --install       flash over USB-MIDI
#
# Device builds need JieLi toolchain + 3 AC79 SDK files:
#   base/tools/setup_toolchain.sh   (pinned by base/tools/toolchain.lock)
set -euo pipefail
cd "$(dirname "$0")"
PY=python3
[ -x base/.venv/bin/python ] && PY=base/.venv/bin/python

args=()
install=0
for a in "$@"; do
    if [ "$a" = "--install" ]; then install=1; else args+=("$a"); fi
done

if [ "$install" = 1 ]; then
    fwsc="${FWSC:-app/build/cammy.fwsc}"
    if [ "${#args[@]}" -eq 0 ] && [ ! -f "$fwsc" ]; then
        "$PY" base/tools/build.py app
    fi
    exec "$PY" base/tools/fm1_install.py "$fwsc"
fi

exec "$PY" base/tools/build.py app "${args[@]}"
