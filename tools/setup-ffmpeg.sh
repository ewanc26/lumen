#!/usr/bin/env bash
# Clone and build the exact FFmpeg-wiiu revision Lumen's playback engine uses.
# The source checkout is kept clean; all build products live outside it.
set -euo pipefail

repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
pin="$(tr -d '[:space:]' < "$repo_root/ffmpeg.ref")"
url="${FFMPEG_URL:-https://github.com/GaryOderNichts/FFmpeg-wiiu.git}"
src="${FFMPEG_DIR:-$repo_root/external/ffmpeg}"
build="${FFMPEG_BUILD_DIR:-$repo_root/external/ffmpeg-build}"

fail() {
   printf 'setup-ffmpeg: %s\n' "$*" >&2
   exit 1
}

[ ${#pin} -eq 40 ] || fail "ffmpeg.ref must contain a 40-character commit SHA"

if [ ! -d "$src/.git" ]; then
   printf 'setup-ffmpeg: cloning %s\n' "$url"
   mkdir -p "$(dirname "$src")"
   git clone "$url" "$src"
fi

printf 'setup-ffmpeg: checking out %s\n' "$pin"
git -C "$src" fetch --tags origin
git -C "$src" checkout --detach "$pin"

actual="$(git -C "$src" rev-parse HEAD)"
[ "$actual" = "$pin" ] || fail "checkout is $actual, expected $pin"

if [ -n "$(git -C "$src" status --porcelain)" ]; then
   fail "FFmpeg checkout is dirty; refusing to build against local modifications"
fi

if [ "${1:-}" = "--check-only" ]; then
   printf 'setup-ffmpeg: verified clean checkout at %s\n' "$pin"
   exit 0
fi

devkitpro="${DEVKITPRO:-/opt/devkitpro}"
devkitppc="${DEVKITPPC:-$devkitpro/devkitPPC}"
wut_root="${WUT_ROOT:-$devkitpro/wut}"
[ -d "$devkitpro" ] || fail "devkitPro not found at $devkitpro (set DEVKITPRO)"
[ -x "$devkitppc/bin/powerpc-eabi-gcc" ] || \
   fail "devkitPPC not found at $devkitppc (set DEVKITPPC)"
[ -d "$wut_root" ] || fail "wut not found at $wut_root (set WUT_ROOT)"

export DEVKITPRO="$devkitpro"
export DEVKITPPC="$devkitppc"
export WUT_ROOT="$wut_root"
export PATH="$devkitppc/bin:$PATH"

install="$build/install"
mkdir -p "$build"
printf 'setup-ffmpeg: building minimal static libraries\n'
(
   cd "$build"
   "$src/configure" \
      --prefix="$install" \
      --enable-cross-compile \
      --cross-prefix="$devkitppc/bin/powerpc-eabi-" \
      --disable-shared --enable-static \
      --disable-programs --disable-doc --disable-autodetect \
      --disable-everything \
      --disable-network --disable-protocols --disable-devices --disable-avdevice \
      --disable-avfilter --disable-postproc --disable-swscale --disable-swresample \
      --disable-runtime-cpudetect --disable-pthreads --disable-lzo \
      --enable-decoder=h264_wiiu,aac \
      --enable-demuxer=mov \
      --enable-bsf=h264_mp4toannexb \
      --arch=ppc --cpu=750 --target-os=none \
      --extra-cflags="-D__WIIU__ -O2 -fomit-frame-pointer -mcpu=750 -meabi -mhard-float -I$wut_root/include" \
      --extra-ldflags="-Wl,-q -Wl,-z,nocopyreloc -specs=$wut_root/share/wut.specs -L$wut_root/lib -lwut" \
      --disable-debug --disable-bzlib --disable-iconv --disable-lzma \
      --disable-securetransport --disable-xlib --disable-zlib
   make -j4
   make install
)

for lib in libavformat.a libavcodec.a libavutil.a; do
   [ -f "$install/lib/$lib" ] || fail "expected library was not installed: $lib"
done
printf 'setup-ffmpeg: ready at %s\n' "$install"
