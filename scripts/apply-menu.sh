#!/usr/bin/env bash
# Orbis XEMU's own menu: menu/ui-ps4/* (ps4-theme.h, ps4-launcher.cc, ps4-hud.cc) replace the files
# of the same name that patches/xemu-ps4.patch put in xemu's ui/ps4/. Copies only what changed, so
# ninja rebuilds only what it has to. Safe to run any number of times.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
source "$HERE/env.sh"
SRC="$XEMUPS4/menu/ui-ps4"
DST="$XEMU_SRC/ui/ps4"
[ -d "$DST" ] || { echo "apply-menu: $DST not there yet (run the clone stage first)"; exit 0; }
n=0
for f in "$SRC"/*; do
    b="$(basename "$f")"
    if ! cmp -s "$f" "$DST/$b"; then
        cp "$f" "$DST/$b"
        n=$((n+1))
        echo "== menu: $b"
    fi
done
[ "$n" -gt 0 ] || echo "== menu: up to date"
