#!/usr/bin/env bash
# Linux build (native or WSL). Usage: tools/build-linux.sh [target...]   (default: SonicHeroes)
# Env: SH_BUILD_DIR (default ~/shbuild), SH_JOBS (default 2), SH_PPC_DIR (default <repo>/ppc).
# Needs: clang, cmake, ninja, pkg-config and the SDL3 build deps (X11/Wayland/ALSA/Pulse/udev dev packages).
set -e
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BUILD="${SH_BUILD_DIR:-$HOME/shbuild}"
PPC="${SH_PPC_DIR:-$ROOT/ppc}"
# Dawn patched as on Windows (tools/build_dawn_linux.sh), when built: SH_DAWN_DIR, default ~/dawn-linux/install.
DAWN="${SH_DAWN_DIR:-$HOME/dawn-linux/install}"
DAWN_ARGS=()
if [ -f "$DAWN/lib/cmake/Dawn/DawnConfig.cmake" ] || [ -f "$DAWN/lib64/cmake/Dawn/DawnConfig.cmake" ]; then
    # -UDawn_DIR: a build dir configured before keeps the downloaded package's DawnConfig otherwise.
    DAWN_ARGS=(-DAURORA_DAWN_PROVIDER=package -DFETCHCONTENT_SOURCE_DIR_DAWN_PREBUILT="$DAWN" -UDawn_DIR)
else
    echo "build-linux: no patched Dawn in $DAWN (tools/build_dawn_linux.sh): using the prebuilt one" >&2
fi
if [ ! -f "$BUILD/build.ninja" ] ||
   { [ ${#DAWN_ARGS[@]} -gt 0 ] && ! grep -qx "FETCHCONTENT_SOURCE_DIR_DAWN_PREBUILT:PATH=$DAWN" "$BUILD/CMakeCache.txt"; }; then
    cmake -S "$ROOT" -B "$BUILD" -G Ninja -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DSH_PPC_DIR="$PPC" "${DAWN_ARGS[@]}"
fi
if [ $# -eq 0 ]; then set -- SonicHeroes; fi
nice -n 10 cmake --build "$BUILD" -j "${SH_JOBS:-2}" --target "$@"
