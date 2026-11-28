#!/usr/bin/env bash
# Refresh the CA bundle shipped in romfs. Verification of this host-side
# download relies on the host's own trust store; Lumen itself never disables
# TLS verification and always passes this bundle to Wolfram.
set -euo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
target="$root/romfs/cacert.pem"
stamp="$root/romfs/cacert.refreshed"
tmp="$(mktemp)"
trap 'rm -f "$tmp"' EXIT

curl --fail --silent --show-error --location --max-time 60 \
   'https://curl.se/ca/cacert.pem' --output "$tmp"

if ! grep -q 'BEGIN CERTIFICATE' "$tmp"; then
   echo 'update-cacert: download did not contain PEM certificates' >&2
   exit 1
fi

mv "$tmp" "$target"
date -u +%F > "$stamp"
trap - EXIT
echo "update-cacert: wrote $target, refreshed $(cat "$stamp")"
