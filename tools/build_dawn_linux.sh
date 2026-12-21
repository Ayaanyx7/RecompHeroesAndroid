#!/usr/bin/env bash
# Builds Dawn (WebGPU) for Linux with the same patches as tools/build_dawn.cmd: three swapchain buffers in
# every present mode (tools/dawn/dawn-3-buffers.patch) and a lost Vulkan surface reported as Lost instead of
# losing the device (tools/dawn/dawn-surface-lost.patch). Linux links Dawn statically, so the result is an
# install tree (default ~/dawn-linux/install) that tools/build-linux.sh uses instead of the prebuilt package.
# Same source and settings as the prebuilt: DAWN_REF is AURORA_DAWN_REF (lib/GXRuntime/graphics/aurora/
# CMakeLists.txt), tools/dawn/ci.cmake the release workflow's settings.
# Usage: tools/build_dawn_linux.sh [work folder]   Env: SH_JOBS (default 2).
# Needs: git, clang, lld, cmake, ninja, python3 and the X11/Wayland dev packages.
set -e
DAWN_REF=266c1cf8de969a364afa4fa49311631fc99a881e
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
W="${1:-$HOME/dawn-linux}"
if [ ! -d "$W/src/.git" ]; then
    git init -q "$W/src"
    git -C "$W/src" remote add origin https://github.com/encounter/dawn.git
fi
git -C "$W/src" fetch -q --depth 1 origin "$DAWN_REF"
git -C "$W/src" checkout -q -f FETCH_HEAD
git -C "$W/src" apply "$ROOT/tools/dawn/dawn-3-buffers.patch"
git -C "$W/src" apply "$ROOT/tools/dawn/dawn-surface-lost.patch"
cmake -S "$W/src" -B "$W/build" -G Ninja -C "$ROOT/tools/dawn/ci.cmake" -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX="$W/install"
nice -n 10 cmake --build "$W/build" -j "${SH_JOBS:-2}"
cmake --install "$W/build"
echo "$W/install"
