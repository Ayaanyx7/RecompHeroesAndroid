#!/bin/bash
# Minimal LGPL FFmpeg 7.1.1 (source in /root/ffbuild, https://ffmpeg.org/releases/ffmpeg-7.1.1.tar.xz) for the native movie player: MPEG-PS demuxer, MPEG-1/2 video and ADX decoders.
# And WebM with AV1 for the previews of the settings, with dav1d 1.5.1 inside (BSD-2; source in /root/ffbuild/dav1d-1.5.1,
# https://downloads.videolan.org/pub/videolan/dav1d/1.5.1/dav1d-1.5.1.tar.xz; needs meson, ninja and nasm).
# Usage (Linux or WSL, as root): tools/build_ffmpeg.sh. SH_REPO=<repo folder> writes the results into another checkout.
set -e
SRC=/root/ffbuild/ffmpeg-7.1.1
DAV1D=/root/ffbuild/dav1d-1.5.1
COMMON="--enable-shared --disable-static --disable-everything --disable-programs --disable-doc --disable-network \
 --disable-autodetect --disable-avdevice --disable-swscale --disable-swresample --disable-postproc --disable-avfilter \
 --enable-demuxer=mpegps,mpegvideo,adx,matroska --enable-decoder=mpeg1video,mpeg2video,adpcm_adx,libdav1d \
 --enable-parser=mpegvideo,av1 --enable-protocol=file --enable-libdav1d --pkg-config=pkg-config --pkg-config-flags=--static"
build() {  # name extra...
  local B=/root/ffbuild/b_$1; rm -rf "$B"; mkdir -p "$B"; cd "$B"; shift
  nice -n 15 "$SRC/configure" --prefix="$B/inst" $COMMON "$@" > cfg.log 2>&1 || { tail -20 cfg.log; exit 1; }
  nice -n 15 make -j 12 > make.log 2>&1 || { tail -30 make.log; exit 1; }
  make install > inst.log 2>&1
  ls -la "$B/inst/bin" "$B/inst/lib" 2>/dev/null | grep -E "\.dll|\.so" 
}
dav1d() {  # name extra...
  local B=/root/ffbuild/dav1d_$1; rm -rf "$B"; shift
  nice -n 15 meson setup "$B" "$DAV1D" --prefix="$B/inst" --libdir=lib --buildtype=release --default-library=static \
    -Dbitdepths=8 -Denable_tools=false -Denable_tests=false "$@" > /dev/null
  nice -n 15 ninja -C "$B" install > /dev/null
  export PKG_CONFIG_LIBDIR="$B/inst/lib/pkgconfig"
}
dav1d win --cross-file "$DAV1D/package/crossfiles/x86_64-w64-mingw32.meson"
build win --arch=x86_64 --target-os=mingw32 --cross-prefix=x86_64-w64-mingw32- --enable-w32threads --extra-ldflags="-static-libgcc -static"
dav1d linux -Db_staticpic=true
build linux --enable-pthreads
x86_64-w64-mingw32-objdump -p /root/ffbuild/b_win/inst/bin/avcodec-61.dll | grep "DLL Name"
# Into the repo: headers (runtime/src/third_party/ffmpeg/include), libraries (res/ffmpeg/win, res/ffmpeg/linux).
D="${SH_REPO:-$(cd "$(dirname "$0")/.." && pwd)}"
rm -rf "$D/runtime/src/third_party/ffmpeg/include"; mkdir -p "$D/runtime/src/third_party/ffmpeg" "$D/res/ffmpeg/win" "$D/res/ffmpeg/linux"
cp -r /root/ffbuild/b_win/inst/include "$D/runtime/src/third_party/ffmpeg/"
cp /root/ffbuild/b_win/inst/bin/*.dll "$D/res/ffmpeg/win/"
cp -L /root/ffbuild/b_linux/inst/lib/libavcodec.so.61 /root/ffbuild/b_linux/inst/lib/libavformat.so.61 /root/ffbuild/b_linux/inst/lib/libavutil.so.59 "$D/res/ffmpeg/linux/"
cp "$SRC/COPYING.LGPLv2.1" "$D/res/ffmpeg/"
cp "$DAV1D/COPYING" "$D/res/ffmpeg/COPYING.dav1d"
