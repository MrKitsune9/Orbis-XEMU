#!/usr/bin/env bash
# Puts the package in the console's /data/pkg and removes this app's older packages there
# (kit/scripts/upload.sh: the same name replaces the earlier ones).
#   scripts/upload-to-console.sh out/Orbis-XEMU-vXX.YY.pkg [console-ip]
# Run it from Windows (Git Bash), not from WSL: uploads sent from inside WSL were undone on the
# console. The console: the argument, PS4_HOST, or 192.168.0.90 (where /data/xemu has the BIOS,
# the hard disk image and the games).
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
exec bash "$HERE/../kit/scripts/upload.sh" "${1:?package path}" "${2:-${PS4_HOST:-192.168.0.90}}"
