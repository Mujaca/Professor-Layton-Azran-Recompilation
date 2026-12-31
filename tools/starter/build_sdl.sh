#!/bin/sh
# Baut libSDL3.so.0 fuer das Linux-Paket (make_builder.py --target linux --sdl).
#
#   sh tools/starter/build_sdl.sh <arbeitsordner> <ausgabeordner>
#
# Laeuft als root in ubuntu:22.04 (glibc 2.35, .github/workflows/release-builder.yml).
# Das Quellpaket wird geladen und gegen SHA256 geprueft. X11, Wayland, Ton und
# udev bindet SDL erst zur Laufzeit ein: was fehlt, stoert nicht.
set -eu
V=3.4.22
SHA256=60311d7eb782ba4db8dcf29c01c25e04071973a464a31dd96016dcdbe3ec9427
work=$1 out=$2
export DEBIAN_FRONTEND=noninteractive
apt-get update -q
apt-get install -qy --no-install-recommends ca-certificates curl build-essential cmake ninja-build pkg-config \
    libasound2-dev libpulse-dev libpipewire-0.3-dev libx11-dev libxext-dev libxrandr-dev libxcursor-dev \
    libxfixes-dev libxi-dev libxss-dev libxtst-dev libxkbcommon-dev libwayland-dev wayland-protocols \
    libdecor-0-dev libdrm-dev libgbm-dev libegl-dev libgl-dev libgles-dev libdbus-1-dev libibus-1.0-dev \
    libudev-dev libusb-1.0-0-dev
mkdir -p "$work" "$out"
curl -fsSL -o "$work/sdl.tar.gz" \
    "https://github.com/libsdl-org/SDL/releases/download/release-$V/SDL3-$V.tar.gz"
echo "$SHA256  $work/sdl.tar.gz" | sha256sum -c -
tar xzf "$work/sdl.tar.gz" -C "$work"
cmake -S "$work/SDL3-$V" -B "$work/build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DSDL_SHARED=ON -DSDL_STATIC=OFF -DSDL_TESTS=OFF -DSDL_EXAMPLES=OFF
cmake --build "$work/build"
cp -L "$work/build/libSDL3.so.0" "$out/libSDL3.so.0"
strip --strip-unneeded "$out/libSDL3.so.0"
# Nur die glibc darf fest gebunden sein.
readelf -d "$out/libSDL3.so.0" | grep NEEDED
if readelf -d "$out/libSDL3.so.0" | grep NEEDED | grep -vE 'lib(c|m|dl|pthread|rt)\.so'; then
    echo "FEHLER: SDL3 haengt fest an einer weiteren Bibliothek" >&2
    exit 1
fi
