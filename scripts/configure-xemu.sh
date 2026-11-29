#!/usr/bin/env bash
# Configure xemu (QEMU's configure + meson) for the PS4: i386-softmmu only, the toolchain/bin
# wrappers as compilers, pkg-config confined to this port's sysroot, no tools/docs/guest agent, no
# rust. Meson's build.ninja goes to ~/xemups4-build/build/xemu.
#   configure-xemu.sh [extra configure args...]
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
source "$HERE/env.sh"
BIN="$XEMUPS4/toolchain/bin"

export PKG_CONFIG=pkg-config
export PKG_CONFIG_LIBDIR="$PS4_SYSROOT/lib/pkgconfig:$PS4_SYSROOT/libdata/pkgconfig:$PS4_SYSROOT/share/pkgconfig"
unset PKG_CONFIG_PATH
export AR="$PS4_AR" RANLIB="$PS4_RANLIB" NM="llvm-nm-$CLANG_VER" STRIP="llvm-strip-$CLANG_VER" \
       OBJCOPY="llvm-objcopy-$CLANG_VER" READELF="llvm-readelf-$CLANG_VER" LD="$PS4_LD"
# link probes see the C library's resolver and the compat library, as the final link will
export PS4_APP_LDFLAGS="-lSceNet $PS4_SYSROOT/lib/libps4compat.a"
export PS4_RT_LIB=

# meson subprojects: configure below runs with --disable-download, so they must be checked out first.
# clone-xemu.sh copies them from XEMU_MIRROR when there is one; otherwise exactly THESE are downloaded
# (needs internet and git). Not all of them: Rust crates and the like are not wanted. curl and xxhash are
# wrap-file archives (the original mirror kept them in packagecache); curl is built without TLS below.
SUBPROJECTS="SPIRV-Reflect VulkanMemoryAllocator genconfig glslang imgui implot keycodemapdb nlohmann_json
             nv2a_vsh_cpu slirp tomlplusplus volk berkeley-softfloat-3 berkeley-testfloat-3 sdl3
             curl xxhash"
VENV_MESON="$PSB/venv/bin/meson"
[ -x "$VENV_MESON" ] || VENV_MESON="$(command -v meson)"
missing=""
# (curl and xxhash are checked out as curl-X.Y.Z / xxhash-X.Y.Z, hence the glob)
for s in $SUBPROJECTS; do compgen -G "$XEMU_SRC/subprojects/$s*/" >/dev/null || missing="$missing $s"; done
if [ -n "$missing" ]; then
    echo "== downloading xemu's meson subprojects:$missing"
    # shellcheck disable=SC2086
    ( cd "$XEMU_SRC" && "$VENV_MESON" subprojects download $missing )
fi
# drop checkouts that are not in the list (left by an earlier 'subprojects download' without names)
for d in "$XEMU_SRC"/subprojects/*/; do
    d="$(basename "$d")"
    case " $SUBPROJECTS packagefiles packagecache " in *" $d "*) ;; curl-*|xxhash-*|xxHash-*) ;; *) echo "== removing extra subproject $d"; rm -rf "$XEMU_SRC/subprojects/$d";; esac
done
# wrap-git checkouts made outside meson's setup lack the overlay (patch_directory) meson copies in itself
for s in berkeley-softfloat-3 berkeley-testfloat-3; do
    [ -d "$XEMU_SRC/subprojects/$s" ] && cp -rn "$XEMU_SRC/subprojects/packagefiles/$s/." "$XEMU_SRC/subprojects/$s/" 2>/dev/null || true
done

# xemu's meson.build falls back to a bundled curl built with OpenSSL (for update checks and bug reports,
# which are useless on the PS4). OpenSSL is not built here, so curl is built WITHOUT TLS: it still
# compiles and links for util/http.c and ui/xui, only https requests fail at run time. Idempotent.
if grep -q "'ssl=enabled'" "$XEMU_SRC/meson.build"; then
    sed -i -e "s/'ssl=enabled'/'ssl=disabled'/" -e "s/curl_platform_opts = \['openssl=enabled'\]/curl_platform_opts = ['openssl=disabled']/" "$XEMU_SRC/meson.build"
    echo "== xemu meson.build: bundled curl without TLS"
fi

# the OpenOrbis headers declare ioctl() in both stropts.h and sys/ioctl.h, differently: curl's
# if2ip.c includes both, so the stropts.h include goes
for d in "$XEMU_SRC"/subprojects/curl-*/; do
    [ -d "$d" ] && grep -rlE "^#[[:space:]]*include <stropts.h>" "$d/lib" "$d/src" 2>/dev/null |
        xargs -r sed -i 's|^#[[:space:]]*include <stropts.h>.*|/* PS4: stropts.h conflicts with sys/ioctl.h */|'
done
mkdir -p "$XEMU_BUILD"
cd "$XEMU_BUILD"
"$XEMU_SRC/configure" \
    --cross-prefix=x86_64-ps4- --cc="$BIN/ps4-cc" --cxx="$BIN/ps4-c++" --host-cc=gcc \
    --target-list=i386-softmmu \
    --extra-cflags="-DXBOX=1 -march=btver2 -Wno-error=redundant-decls -I$PS4_KIT/runtime" \
    --extra-cxxflags="-I$PS4_KIT/runtime" \
    --disable-werror --disable-docs --disable-tools --disable-guest-agent --disable-rust \
    --disable-plugins --disable-curl --disable-vnc --disable-gtk --disable-spice --enable-slirp \
    --disable-capstone --disable-keyring --disable-libudev --disable-alsa --disable-oss --disable-pa \
    --disable-pipewire --disable-jack --disable-sndio --disable-tpm --disable-vhost-user \
    --disable-vhost-net --disable-vhost-kernel --disable-vhost-vdpa --disable-linux-aio \
    --disable-linux-io-uring --disable-bpf --disable-seccomp --disable-cap-ng --disable-attr \
    --disable-libssh --disable-libnfs --disable-rbd --disable-glusterfs --disable-libiscsi \
    --disable-zstd --disable-bzip2 --disable-lzo --disable-snappy --disable-lzfse \
    --disable-gnutls --disable-nettle --disable-gcrypt --disable-crypto-afalg --disable-auth-pam \
    --disable-libusb --disable-usb-redir --disable-smartcard --disable-u2f --disable-virglrenderer \
    --disable-opengl --disable-png --disable-vte --disable-xkbcommon --disable-dbus-display \
    --disable-multiprocess --disable-qom-cast-debug --disable-download \
    --with-coroutine=sigaltstack --audio-drv-list=sdl \
    "$@"
