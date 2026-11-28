#!/usr/bin/env bash
# Clone and build the exact Wolfram revision Lumen is written against.
# Run from anywhere; the pin lives in wolfram.ref at the repository root.
set -euo pipefail

repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
pin="$(tr -d '[:space:]' < "$repo_root/wolfram.ref")"
url="${WOLFRAM_URL:-https://github.com/ewanc26/wolfram.git}"
dir="${WOLFRAM_DIR:-$repo_root/external/wolfram}"

fail() {
   printf 'setup-wolfram: %s\n' "$*" >&2
   exit 1
}

[ ${#pin} -eq 40 ] || fail "wolfram.ref must contain a 40-character commit SHA"

if [ ! -d "$dir/.git" ]; then
   printf 'setup-wolfram: cloning %s\n' "$url"
   git clone "$url" "$dir"
fi

printf 'setup-wolfram: checking out %s\n' "$pin"
git -C "$dir" fetch --tags origin
git -C "$dir" checkout --detach "$pin"

actual="$(git -C "$dir" rev-parse HEAD)"
[ "$actual" = "$pin" ] || fail "checkout is $actual, expected $pin"

if [ -n "$(git -C "$dir" status --porcelain)" ]; then
   fail "Wolfram checkout is dirty; refusing to build against local modifications"
fi

if [ "${1:-}" = "--check-only" ]; then
   printf 'setup-wolfram: verified clean checkout at %s\n' "$pin"
   exit 0
fi

devkitpro="${DEVKITPRO:-/opt/devkitpro}"
[ -d "$devkitpro" ] || fail "devkitPro not found at $devkitpro (set DEVKITPRO)"
export DEVKITPRO

toolchain="$dir/.devdeps/wiiu.cmake"
[ -f "$toolchain" ] || fail "Wolfram Wii U toolchain file not found: $toolchain"

printf 'setup-wolfram: building Wii U static library\n'
cmake -S "$dir" -B "$dir/build-wiiu" \
   -DCMAKE_TOOLCHAIN_FILE="$toolchain" \
   -DWOLFRAM_BUILD_WIIU=ON \
   -DWOLFRAM_BUILD_TESTS=OFF \
   -DWOLFRAM_BUILD_EXAMPLES=OFF
# Build only the SDK target: cJSON's own test executables are irrelevant here
# and need host link settings that the cross toolchain does not provide.
cmake --build "$dir/build-wiiu" --target wolfram --parallel

printf 'setup-wolfram: ready at %s/build-wiiu\n' "$dir"
