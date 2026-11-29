#!/usr/bin/env bash
# One-time: the WSL build tree ~/xemups4-build and the space-free link ~/xemups4 to this repo.
# Nothing is copied from another project: the sysroot (libc++, libc overlay, zlib, glib, pixman,
# SDL3...) and Mesa's RADV are built by build.sh (libcxx, mesa, deps).
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
REPO="$(cd "$HERE/.." && pwd)"
# the link: linker flags break on spaces in the repo path ("PS4 Projects"), and the build tree must be
# on WSL's own file system (several times faster than /mnt/c)
if [ -L "$HOME/xemups4" ] || [ ! -e "$HOME/xemups4" ]; then ln -sfn "$REPO" "$HOME/xemups4"
elif [ "$(readlink -f "$HOME/xemups4")" != "$REPO" ]; then echo "$HOME/xemups4 exists and is not this repo" >&2; exit 1; fi
source "$HERE/env.sh"
mkdir -p "$PSB/src" "$PSB/build" "$PSB/out" "$PSB/logs" "$PSB/oelf" "$PSB/host-tools/bin" "$PS4_SYSROOT"
echo "build tree: $PSB   repo link: $HOME/xemups4 -> $REPO   jobs: $JOBS"
