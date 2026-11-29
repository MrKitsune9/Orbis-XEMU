#!/usr/bin/env bash
# Package the PS4 xemu build (after build-xemu.sh) as XEMU00001 ("Orbis XEMU") with the kit's make-pkg.sh
# (IV0000-XEMU00001_00-XEMUPS4000000000.pkg: the IDs stay, so an update installs over earlier
# builds and keeps /data/xemu). Copies it to out/Orbis-XEMU-vXX.YY.pkg in this repo (older ones there
# are kept) and keeps the build's symbols in ~/xemups4-build/oelf/vXX.YY.elf for crash logs.
#   XEMU_VERSION=00.16 package-xemu.sh
# The console gets the package from Windows (Git Bash): scripts/upload-to-console.sh.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
source "$HERE/env.sh"
B="$XEMU_BUILD"
EBOOT="$B/eboot/eboot.bin"
VERSION="${XEMU_VERSION:?XEMU_VERSION=XX.YY}"

[ -f "$EBOOT" ] || { echo "missing $EBOOT: build first" >&2; exit 1; }
# a real PS4 eboot.bin is a fake-signed ELF (SELF, magic 4f 15 3d 1d); anything else never opens
[ "$(head -c 4 "$EBOOT" | od -An -tx1 | tr -d ' \n')" = 4f153d1d ] || { echo "$EBOOT is not a PS4 SELF" >&2; exit 1; }
for f in icon0.png pic1.png; do
    [ "$(head -c 8 "$XEMUPS4/sce_sys/$f" | od -An -tx1 | tr -d ' \n')" = 89504e470d0a1a0a ] || { echo "sce_sys/$f is not a valid PNG" >&2; exit 1; }
done
[[ "$VERSION" =~ ^[0-9][0-9]\.[0-9][0-9]$ ]] || { echo "version must look like 00.16" >&2; exit 1; }
STAGE="$PSB/build/xemu-stage"
rm -rf "$STAGE"
mkdir -p "$STAGE/sce_sys"
cp "$EBOOT" "$STAGE/eboot.bin"
cp "$XEMUPS4/sce_sys/icon0.png" "$XEMUPS4/sce_sys/pic1.png" "$STAGE/sce_sys/"
# the menus' fonts (xemu's data/, Apache-2.0 with its licence): /app0/data
mkdir -p "$STAGE/data"
cp "$XEMU_SRC/data/Roboto-Medium.ttf" "$XEMU_SRC/data/RobotoCondensed-Regular.ttf" \
   "$XEMU_SRC/data/Roboto-LICENSE.txt" "$STAGE/data/"
echo "$VERSION" > "$STAGE/version.txt"
# TITLE is what the PS4 home screen shows under the icon
TITLE="${XEMU_TITLE:-Orbis XEMU}"
PKG="$(NO_RIGHT_SPRX=1 PSB="$PSB" bash "$PS4_KIT/scripts/make-pkg.sh" "$STAGE" XEMU00001 "$TITLE" "$VERSION" XEMUPS4 "$PSB/out" | tail -1)"
ls -la "$PKG"
mkdir -p "$XEMUPS4/out"
NAME="Orbis-XEMU-v$VERSION.pkg"
cp "$PKG" "$XEMUPS4/out/$NAME"
mkdir -p "$PSB/oelf"
cp "$B/eboot/xemu.oelf" "$PSB/oelf/v$VERSION.oelf"
cp "$B/qemu-system-i386" "$PSB/oelf/v$VERSION.elf"
echo "out/$NAME"
