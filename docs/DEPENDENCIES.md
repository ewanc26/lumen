# Lumen dependencies

## Wolfram (required, pinned)

Lumen uses [Wolfram](https://github.com/ewanc26/wolfram) as its foundational C23 AT Protocol SDK: HTTP/XRPC transport, curl + mbedTLS TLS, cJSON, image decoding, validation helpers, retries/rate limits and the canonical `wf_status` error model.

- **Required revision:** `v0.48.0`
- **Commit:** `5fad3c526b79a7c53402bbe207b6d423f773c096`
- The same commit is recorded in `wolfram.ref` and used by `tools/setup-wolfram.sh`.
- Setup: `./tools/setup-wolfram.sh` clones and builds the exact revision into `external/wolfram/build-wiiu`. `--check-only` verifies the pin without building.
- The script refuses a dirty checkout, so no uncommitted Wolfram changes can leak into a Lumen build.
- Lumen does not vendor or modify Wolfram in its repository. Wolfram remains independently buildable and remains compatible with Cobalt and Indigo.
- Any future Wolfram change needed by Lumen must be a published upstream commit, added to this document, and updated in `wolfram.ref` together with the reason for the bump.

Lumen talks to Wolfram only through public headers in `include/wolfram/` (`wolfram.h`, `xrpc.h`, `json.h`, `util.h`, `syntax.h`, `image.h`, `wiiu.h`, and related modules). Stream.place endpoints and media handling are Lumen-side code.

## FFmpeg-wiiu (required, pinned)

Lumen uses [FFmpeg-wiiu](https://github.com/GaryOderNichts/FFmpeg-wiiu) only for in-memory fMP4 demuxing and H.264/AAC decoding. It is not a general media player and is never given a URL.

- **Commit:** `24997bdb3e5a3bc666f05e1497b0c102390f9ae0`
- The same commit is recorded in `ffmpeg.ref` and used by `tools/setup-ffmpeg.sh`.
- Setup: `./tools/setup-ffmpeg.sh` clones the exact revision, refuses a dirty checkout, builds out-of-tree into `external/ffmpeg-build/install`, and installs only the static libraries and headers Lumen needs. `--check-only` verifies the checkout pin without building.
- Enabled components: `libavformat` with the `mov` demuxer, `libavcodec` with `h264_wiiu` and `aac`, `libavutil`, and the `h264_mp4toannexb` bitstream filter.
- Disabled: networking, protocols, devices, filters, swscale, resampling, programs and docs. All bytes are fetched by Wolfram and fed through a bounded non-seekable AVIO buffer, so Wolfram remains the only HTTPS/TLS layer.
- Licence: LGPL-2.1-or-later for the built libraries. FFmpeg is a build-time/runtime library dependency, not vendored source in this repository.
- The Wii U H.264 decoder reserves roughly 40 MB, so Lumen keeps only one video decoder active and uses conservative buffer limits.

## Wii U system / devkitPro

- devkitPro devkitPPC + WUT (tested locally with devkitPPC r50-1 / GCC 16.1.0, wut 1.9.1).
- CI cross-builds in `devkitpro/devkitppc@sha256:04bab308c032848c1ca5a09c02b4aaa4d505efd7996aab05b9a4eb15231b2868`, pinned by manifest digest on 2026-11-28 instead of a floating tag. CI checks that this image supplies the SDL2, SDL2_image, SDL2_ttf, curl and mbedTLS libraries and headers before building.
- Wii U portlibs: curl 8.7.1 (mbedTLS backend), mbedTLS 2.28.8, SDL2 2.32.10, SDL2_image, SDL2_ttf.
- TLS 1.2 is the practical ceiling of the installed mbedTLS. Lumen ships a refreshable CA bundle and enables certificate verification; it never disables verification.
- Wii U builds require a per-installation entropy seed for Wolfram's TLS RNG. See `docs/RESEARCH.md`.

## Cobalt

Cobalt is a development reference only, not a runtime dependency. Lumen follows its WUT/SDL2 lifecycle, input, dual-screen and packaging patterns without copying its Bluesky-specific implementation.

## Third-party assets and licences

- Lumen source: AGPL-3.0-only (see `LICENSE`).
- Wolfram, Cobalt and Indigo: AGPL-3.0. Wolfram is a build-time/runtime library dependency, not vendored source in this repository.
- FFmpeg-wiiu: LGPL-2.1-or-later. Static libraries are built by `tools/setup-ffmpeg.sh`; source is not vendored in this repository.
- Bundled `romfs/font.ttf` and `romfs/fallback.ttf`: SIL Open Font License 1.1; licence text in `romfs/OFL.txt`, details in `romfs/FONTS.md`.
- Bundled `romfs/icons.ttf` and `romfs/icons-fill.ttf`: Phosphor Icons, MIT; licence text in `romfs/PHOSPHOR-LICENSE.txt`.
- `romfs/cacert.pem`: Mozilla CA bundle, refreshed by `tools/update-cacert.sh`; used with certificate verification enabled. Refresh at least every 180 days: the script writes the UTC date to `romfs/cacert.refreshed`, and `make test` fails if that date is older than 180 days (`tests/check_cacert_cadence.py`). Expiring individual certificates fail `tests/check_cacert_expiry.py` at 90 days, so a refresh may be needed earlier than the cadence.
- Lumen's splash/icon artwork in `assets/` was generated for this project and contains no Nintendo or Stream.place branding.
- Lumen is unofficial and community-developed. It is not endorsed by Nintendo or Stream.place.
