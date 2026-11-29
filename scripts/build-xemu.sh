#!/usr/bin/env bash
# Build xemu for the PS4 in ~/xemups4-build/build/xemu (after configure-xemu.sh) and make eboot.bin
# from it (~/xemups4-build/build/xemu/eboot/).
#   build-xemu.sh [ninja args...]
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
source "$HERE/env.sh"
B="$XEMU_BUILD"

# Meson regenerates its build files (and reruns its CMake subprojects' compiler checks) when a
# meson.build changed: that has to happen with the configure-time link flags, not the eboot's
# below (the kit runtime's C++ made every check program fail to link).
PS4_APP_LDFLAGS="-lSceNet $PS4_SYSROOT/lib/libps4compat.a" PS4_RT_LIB= ninja -C "$B" build.ninja

# ps4-kit's runtime and presenter (port/CMakeLists.txt -> libxemups4_port.a, kit-link.env)
P="$PSB/build/port"
if [ ! -f "$P/build.ninja" ]; then
    ps4_cmake -S "$XEMUPS4/port" -B "$P" -G Ninja -DPS4_MESA_BUILD="$PS4_MESA_BUILD" -DPS4_MESA_SRC="$PS4_MESA_SRC"
fi
ninja -C "$P" >/dev/null
# shellcheck disable=SC1091
source "$P/kit-link.env"

# The program's final link, through toolchain/bin/ps4-c++ (as ps4_kit_app() links an app):
#   - the kit's runtime and presenter, whole (their __wrap_ functions must always be linked)
#   - RADV on GNM, whole archives (Mesa's dispatch tables reach entry points through weak symbols)
#   - the system libraries the frontend calls, /net's protocol libraries, the compat library
#   - the kit's --wrap list: malloc family to the kit heap, large mmaps, the TSC clock, threads on
#     the app's cores, the PS4 resolver, the file layer, one lock around stdio, exit -> the shell
mesa_libs=(
    src/amd/vulkan/libvulkan_radeon.a src/amd/common/libamd_common.a
    src/amd/compiler/libaco.a src/amd/addrlib/libaddrlib.a src/vulkan/util/libvulkan_util.a
    src/compiler/spirv/libvtn.a src/compiler/nir/libnir.a src/compiler/libcompiler.a
    src/util/libxmlconfig.a src/util/libmesa_util.a src/util/libmesa_util_simd.a
    src/util/libmesa_util_clflush.a src/util/libmesa_util_clflushopt.a src/util/libparson.a
    src/util/blake3/libblake3.a src/c11/impl/libmesa_util_c11.a)
ld=(-Wl,--whole-archive "$P/libxemups4_port.a")
for l in "${mesa_libs[@]}"; do ld+=("$PS4_MESA_BUILD/$l"); done
ld+=(-Wl,--no-whole-archive
    "$PS4_SYSROOT/lib/libz.a"
    "$PS4_SYSROOT/lib/libps4compat.a"
    -lSceSysmodule -lSceSystemService -lSceUserService -lSceVideoOut -lSceAudioOut -lScePad
    -lSceNet -lSceCommonDialog -lSceImeDialog)
for fn in $PS4_KIT_WRAPS $PS4_KIT_APP_WRAPS; do ld+=("-Wl,--wrap=$fn"); done
for fn in $PS4_KIT_STDIO_WRAPS; do ld+=("-Wl,--wrap=$fn" "-Wl,--undefined=$fn"); done
export PS4_APP_LDFLAGS="${ld[*]}"
export PS4_CRT1="$PS4_KIT_CRT1"
export PS4_LINK_SCRIPT="$PS4_KIT/toolchain/ps4-link.x"
export PS4_RT_LIB=
# the ENOSYS stubs toolchain/trim-libc.py took out of libc.a, for what still calls them
export PS4_APP_LDFLAGS_END="$PS4_SYSROOT/lib/libc_enosys.a"

# PacBrew's create-fself emits the data PT_LOAD twice for some sizes of .data.rel.ro (the console then
# refuses the app, CE-41839-5). Size-dependent: when it happens, relink with a few bytes of padding in
# that section until the result has exactly one read-write PT_LOAD.
RE="$(command -v "llvm-readelf-${CLANG_VER:-21}" || command -v llvm-readelf || command -v readelf)"
rw_loads() { "$RE" -l -W "$1" 2>/dev/null | grep -cE '^ *LOAD .* RW  ' || true; }
BASE_LDFLAGS="$PS4_APP_LDFLAGS"
mkdir -p "$B/eboot"
good=0
for pad in 0 16 64 256 1024 4096 16384 65536 262144; do
    export PS4_APP_LDFLAGS="$BASE_LDFLAGS"
    if [ "$pad" != 0 ]; then
        printf '__attribute__((section(".data.rel.ro"),used,retain)) const char xemu_pad[%d]={1};\n' "$pad" > "$B/eboot/pad.c"
        "$XEMUPS4/toolchain/bin/ps4-cc" -O2 -fPIE -c "$B/eboot/pad.c" -o "$B/eboot/pad.o"
        export PS4_APP_LDFLAGS="$BASE_LDFLAGS $B/eboot/pad.o"
        rm -f "$B/qemu-system-i386"
        echo "== data segment duplicated by create-fself: relinking with $pad bytes of padding"
    fi
    ninja -C "$B" -j"$JOBS" "$@" qemu-system-i386 || exit 1
    # ELF -> fake SELF, under the plain homebrew identity (RADV gets the 4.5 GiB of direct memory)
    OO_PS4_TOOLCHAIN="$OPENORBIS" "$OPENORBIS/bin/create-fself" -in="$B/qemu-system-i386" \
        -out="$B/eboot/xemu.oelf" --eboot "$B/eboot/eboot.bin" --paid "$PS4_KIT_PAID" --authinfo "$PS4_KIT_AUTH_INFO" || exit 1
    if [ "$(rw_loads "$B/eboot/xemu.oelf")" = 1 ]; then good=1; break; fi
done
[ "$good" = 1 ] || { echo "create-fself kept duplicating the data segment, even with padding" >&2; exit 1; }
cmake -DOELF="$B/eboot/xemu.oelf" -P "$PS4_KIT/toolchain/check-oelf.cmake"
ls -la "$B/eboot/eboot.bin"
