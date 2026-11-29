# Orbis XEMU build settings: the kit's toolchain (kit/: clang 21 + libc++ 21 on the OpenOrbis C runtime,
# the PS4 runtime, RADV on GNM) with this port's build tree and sysroot. Source it from the other scripts.
#
#   ~/xemups4          space-free link to this repo (linker flags break on "PS4 Projects")
#   <repo>/kit         the PS4 kit, now part of this repo (it used to be github.com/iHaiDeeZ/ps4-kit)
#   ~/xemups4-build    ONE build tree: sources, builds, sysroot (libc++, glib, pixman, SDL3, ...) and
#                      Mesa's RADV (build/mesa), built by build.sh from nothing

_ENV_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
export XEMUPS4="${XEMUPS4:-$HOME/xemups4}"
[ -e "$XEMUPS4/kit/ps4-kit.cmake" ] || export XEMUPS4="$(cd "$_ENV_DIR/.." && pwd)"
export PS4_KIT="${PS4_KIT:-$XEMUPS4/kit}"
export PSB="${PSB:-$HOME/xemups4-build}"
export PS4_SYSROOT="${PS4_SYSROOT:-$PSB/sysroot}"
export PS4_MESA_BUILD="${PS4_MESA_BUILD:-$PSB/build/mesa}"
export PS4_MESA_SRC="${PS4_MESA_SRC:-$PSB/src/mesa}"
# Parallel jobs: Mesa/LLVM/QEMU compile units are big; about 2 GB of RAM per job.
if [ -z "${JOBS:-}" ]; then
    _mem_gb=$(awk '/MemTotal/{printf "%d", $2/1048576}' /proc/meminfo 2>/dev/null || echo 8)
    _cpu=$(nproc 2>/dev/null || echo 4)
    JOBS=$(( _mem_gb / 2 )); [ "$JOBS" -lt 1 ] && JOBS=1; [ "$JOBS" -gt "$_cpu" ] && JOBS=$_cpu
    export JOBS
fi
# shellcheck disable=SC1091
source "$PS4_KIT/toolchain/env.sh"
export XEMU_SRC="${XEMU_SRC:-$PSB/src/xemu}"
export XEMU_BUILD="${XEMU_BUILD:-$PSB/build/xemu}"
