#!/usr/bin/env bash
# Orbis XEMU: um comando so, do Git Bash ao .pkg no PS4.
#
#   bash build.sh doctor          confere o que falta (Windows + WSL)
#   bash build.sh all [XX.YY]     faz TUDO do zero: sysroot, Mesa, xemu, .pkg   (horas na 1a vez; retoma de onde parou)
#   bash build.sh upload [ip]     manda o .pkg mais novo de out/ para o PS4 por FTP (roda no Windows)
#
# Etapas avulsas (cada uma so faz o que falta; FORCE=1 refaz):
#   seed      pasta de build ~/xemups4-build e o link ~/xemups4
#   libcxx    libc++ 21 + overlay da libc no sysroot            (kit/toolchain/build-libcxx.sh)
#   mesa      Mesa 26 + patches do PS4: RADV                    (kit/gpu/build-mesa.sh)
#   clone     xemu upstream no commit de patches/BASE.txt + patch do PS4
#   deps      zlib, pixman, glib, SDL3, vulkan, samplerate...   (scripts/build-deps.sh)
#   xemu      configura e compila o xemu -> eboot.bin           (scripts/rebuild-xemu.sh [clean|reconfigure])
#   pkg [XX.YY]  empacota out/Orbis-XEMU-vXX.YY.pkg             (versao padrao: arquivo VERSION)
#   status    o que ja esta pronto
#
# No Git Bash/MSYS2 (Windows) as etapas de compilacao rodam dentro do WSL, chamadas daqui.
# Variaveis: JOBS (padrao: ~1 por 2 GB de RAM), XEMU_TITLE (nome no PS4, padrao "Orbis XEMU"),
# PS4_HOST (IP do PS4, padrao 192.168.0.90), PSB (pasta de build, padrao ~/xemups4-build).
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
cmd="${1:-help}"; [ $# -gt 0 ] && shift

case "$(uname -s 2>/dev/null)" in MINGW*|MSYS*|CYGWIN*) IS_WIN=1;; *) IS_WIN=0;; esac

# --- Git Bash: compilar roda no WSL, enviar roda aqui ---------------------------------------------
if [ "$IS_WIN" = 1 ]; then
    wsl_run() {
        command -v wsl.exe >/dev/null 2>&1 || { echo "wsl.exe nao encontrado: instale o WSL2 + Ubuntu (PowerShell admin: wsl --install -d Ubuntu)" >&2; return 1; }
        local winpath; winpath="$(cygpath -m "$HERE")"
        echo "(Git Bash -> WSL) $winpath"
        MSYS_NO_PATHCONV=1 wsl.exe -e bash -lc 'cd "$(wslpath -a "$1")" && shift && exec bash build.sh "$@"' _ "$winpath" "$@"
    }
    case "$cmd" in
        help|-h|--help) ;;
        upload)
            PKG="${1:-}"; [ $# -gt 0 ] && shift
            [ -n "$PKG" ] || PKG="$(ls -t "$HERE"/out/*.pkg 2>/dev/null | head -1)"
            [ -n "$PKG" ] && [ -f "$PKG" ] || { echo "nenhum .pkg em out/: rode 'bash build.sh all' (ou pkg) antes" >&2; exit 1; }
            exec bash "$HERE/scripts/upload-to-console.sh" "$PKG" "$@" ;;
        doctor)
            echo "== Windows"
            command -v curl >/dev/null 2>&1 && echo "  [ok]   curl (upload por FTP)" || echo "  [FALTA] curl"
            command -v wsl.exe >/dev/null 2>&1 && echo "  [ok]   wsl.exe" || { echo "  [FALTA] wsl.exe -> wsl --install -d Ubuntu (PowerShell admin)"; exit 1; }
            echo; echo "== WSL (compilador)"; wsl_run doctor; exit $? ;;
        *)
            wsl_run "$cmd" "$@"; rc=$?
            if [ $rc -eq 0 ] && { [ "$cmd" = all ] || [ "$cmd" = pkg ]; }; then
                echo; echo "Pronto no WSL. Proximo passo: bash build.sh upload"
                [ "${UPLOAD:-0}" = 1 ] && exec bash "$HERE/build.sh" upload
            fi
            exit $rc ;;
    esac
fi

# --- Linux / WSL ---------------------------------------------------------------------------------
if [ "$cmd" != help ] && [ "$cmd" != -h ] && [ "$cmd" != --help ]; then
    # shellcheck disable=SC1091
    source "$HERE/scripts/env.sh"
    STAMPS="$PSB/.stamps"; mkdir -p "$STAMPS" "$PSB/logs"
fi

run() {   # run <stage> <command...>: com log em $PSB/logs/<stage>.log
    local name="$1"; shift
    echo "==> $name"
    set -o pipefail
    "$@" 2>&1 | tee "$PSB/logs/$name.log"
    local rc=${PIPESTATUS[0]}
    if [ "$rc" -ne 0 ]; then echo; echo "A etapa '$name' falhou (codigo $rc). Log completo: $PSB/logs/$name.log" >&2; return "$rc"; fi
    touch "$STAMPS/$name"
}
done_() { [ -f "$STAMPS/$1" ] && [ "${FORCE:-0}" != 1 ]; }

stage() {   # stage <name> [args]
    local s="$1"; shift
    case "$s" in
        doctor) bash "$HERE/scripts/doctor.sh" ;;
        seed)   run seed   bash "$HERE/scripts/seed-build-tree.sh" ;;
        libcxx) run libcxx bash "$PS4_KIT/toolchain/build-libcxx.sh" ;;
        mesa)   run mesa   bash "$PS4_KIT/gpu/build-mesa.sh" ;;
        clone)  run clone  bash "$HERE/scripts/clone-xemu.sh" ;;
        deps)   run deps   bash "$HERE/scripts/build-deps.sh" all ;;
        xemu)   run xemu   bash "$HERE/scripts/rebuild-xemu.sh" "$@" ;;
        pkg)
            local v="${1:-$(cat "$HERE/VERSION" 2>/dev/null)}"
            [[ "$v" =~ ^[0-9][0-9]\.[0-9][0-9]$ ]] || { echo "versao no formato 00.28 (ou arquivo VERSION)" >&2; return 1; }
            XEMU_VERSION="$v" run pkg bash "$HERE/scripts/package-xemu.sh" ;;
        *) echo "etapa desconhecida: $s" >&2; return 2 ;;
    esac
}

case "$cmd" in
    help|-h|--help) sed -n '2,/^set -uo/p' "$0" | sed '$d' | sed 's/^# \{0,1\}//' ;;
    status)
        echo "pasta de build: $PSB   (JOBS=$JOBS)"
        for s in seed libcxx mesa clone deps xemu pkg; do
            [ -f "$STAMPS/$s" ] && printf '  [feito]    %s\n' "$s" || printf '  [pendente] %s\n' "$s"
        done
        ls -la "$HERE"/out/*.pkg 2>/dev/null | sed 's/^/  /' ;;
    upload) echo "envie pelo Windows (Git Bash): 'bash build.sh upload'. Envios feitos de dentro do WSL sao desfeitos pelo PS4." >&2; exit 1 ;;
    all)
        ver="${1:-}"
        stage doctor || exit 1
        for s in seed libcxx mesa clone deps; do
            if done_ "$s"; then echo "==> $s (ja feito; FORCE=1 refaz)"; else stage "$s" || exit $?; fi
        done
        stage xemu || exit $?
        stage pkg ${ver:+"$ver"} || exit $? ;;
    seed|libcxx|mesa|clone|deps|xemu|pkg|doctor) stage "$cmd" "$@" ;;
    *) echo "comando desconhecido: $cmd (bash build.sh help)" >&2; exit 2 ;;
esac
