#!/usr/bin/env bash
# Builds averne's mpv (nvtegra hwdec + deko3d renderer + native audio) for the
# Switch, plus libuam which its shader compiler needs.
# Result: switch/third_party/mpv-install/lib/libmpv.a
set -euo pipefail
cd "$(dirname "$0")"

mkdir -p third_party
[ -d third_party/mpv ] || git clone --depth 1 https://github.com/averne/mpv.git third_party/mpv
[ -d third_party/libuam ] || git clone --depth 1 https://github.com/averne/libuam.git third_party/libuam

# Container root maps to this user under rootless podman, so the output stays
# ours and apt can install meson and python3-mako.
podman run --rm --user=root -e HOME=/root -v "$PWD:/work" -w /work docker.io/devkitpro/devkita64:latest bash -lc '
set -e
export DEVKITPRO=/opt/devkitpro
PORTLIBS=$DEVKITPRO/portlibs/switch
LIBNX=$DEVKITPRO/libnx
PREFIX=/work/third_party/mpv-install
mkdir -p "$PREFIX"

if [ ! -f "$PREFIX/lib/libuam.a" ]; then
    echo "== libuam =="
    # Meson and mako come from Debian: this image has no pip.
    apt-get update -qq >/dev/null 2>&1
    apt-get install -y -qq --no-install-recommends meson python3-mako bison flex >/dev/null 2>&1
    cd /work/third_party/libuam
    meson setup build --cross-file=/work/third_party/crossfile.txt --prefix="$PREFIX" --buildtype=release > /work/third_party/libuam-configure.log 2>&1 || { tail -30 /work/third_party/libuam-configure.log; exit 1; }
    meson install -C build > /work/third_party/libuam-build.log 2>&1 || { tail -30 /work/third_party/libuam-build.log; exit 1; }
fi

echo "== mpv configure =="
cd /work/third_party/mpv
./bootstrap.py >/dev/null
export PKG_CONFIG_PATH="$PREFIX/lib/pkgconfig:$PORTLIBS/lib/pkgconfig"
export PKG_CONFIG_LIBDIR=
export PATH="$DEVKITPRO/tools/bin:$DEVKITPRO/devkitA64/bin:$PATH"
# waf must use the cross toolchain, not the host gcc.
export CC=aarch64-none-elf-gcc CXX=aarch64-none-elf-g++ AR=aarch64-none-elf-ar \
       NM=aarch64-none-elf-nm RANLIB=aarch64-none-elf-ranlib LD=aarch64-none-elf-g++
rm -rf /work/third_party/mpv-build
if [ ! -f /work/third_party/mpv-build/config.h ]; then
    CFLAGS="-D__SWITCH__ -D_GNU_SOURCE -D_POSIX_VERSION=200809L -I$PORTLIBS/include -isystem $LIBNX/include -O2 -march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIC" \
    LDFLAGS="-specs=$LIBNX/switch.specs -L$PORTLIBS/lib -L$LIBNX/lib -march=armv8-a+crc+crypto -mtp=soft" \
        ./waf configure \
        -o /work/third_party/mpv-build --prefix="$PREFIX" \
        --enable-libmpv-static --disable-libmpv-shared --disable-manpage-build \
        --disable-cplayer --disable-iconv --disable-lua --disable-sdl2 \
        --disable-gl --disable-plain-gl --enable-hos-audio --enable-deko3d \
        > /work/third_party/mpv-configure.log 2>&1 || { tail -40 /work/third_party/mpv-configure.log; exit 1; }
    # SwitchWave needs this on HorizonOS.
    sed -i "s/#define HAVE_POSIX 1/#define HAVE_POSIX 0/" /work/third_party/mpv-build/config.h
fi

echo "== mpv build =="
./waf build -j"$(nproc)" > /work/third_party/mpv-build.log 2>&1 || { tail -40 /work/third_party/mpv-build.log; exit 1; }
./waf install > /dev/null
echo "== done =="
ls -l "$PREFIX/lib/libmpv.a"
'