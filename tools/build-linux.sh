#!/usr/bin/env bash
# Linux build (native or WSL). Usage: tools/build-linux.sh [target...]   (default: SonicHeroes)
# Env: SH_BUILD_DIR (default ~/shbuild), SH_JOBS (default 2), SH_PPC_DIR (default <repo>/ppc).
# Needs: clang, cmake, ninja, pkg-config and the SDL3 build deps (X11/Wayland/ALSA/Pulse/udev dev packages).
set -e
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BUILD="${SH_BUILD_DIR:-$HOME/shbuild}"
PPC="${SH_PPC_DIR:-$ROOT/ppc}"
if [ ! -f "$BUILD/build.ninja" ]; then
    cmake -S "$ROOT" -B "$BUILD" -G Ninja -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DSH_PPC_DIR="$PPC"
fi
if [ $# -eq 0 ]; then set -- SonicHeroes; fi
nice -n 10 cmake --build "$BUILD" -j "${SH_JOBS:-2}" --target "$@"
