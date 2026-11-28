<div align="center">
  <strong>Lumen</strong>

  <p>Unofficial, community-developed Stream.place client for Nintendo Wii U</p>
</div>

Lumen brings Stream.place discovery and viewing to the Wii U. It is a **viewing client only**: it does not broadcast, upload, or create streams.

Source: https://github.com/ewanc26/lumen

> Lumen is an independent community project. It is not endorsed by, affiliated with, or officially connected to Nintendo or Stream.place. No official Nintendo logos or branding assets are used.

## Status

Lumen is in early development. The app foundation, API browsing screens, bounded H.264/AAC fMP4 playback engine, host tests and Wii U cross-build are working locally, but **nothing has been run on an emulator or real Wii U**. Playback is compiled and packaged only; it is not hardware-verified. Progress and verification status are tracked in `docs/RESEARCH.md`, `docs/PLAYBACK.md` and `docs/TESTING.md`. Do not assume a feature works on hardware unless it is explicitly labelled as hardware-verified there.

## What Lumen is building

- Discover, Live, Videos and Creators browsing.
- Creator profiles, thumbnails, titles and available metadata.
- Search using Stream.place's actual API capabilities.
- Video playback within the subset the Wii U can genuinely decode.
- TV as the primary viewing surface; GamePad as browser, information panel and playback controls.
- Full button/d-pad/analog navigation alongside touchscreen input.
- Settings for playback, interface, network timeouts, cache and connectivity testing.

## Architecture

- **Language/runtime:** C on devkitPro/WUT, SDL2 for dual-screen rendering.
- **Foundation:** [Wolfram](https://github.com/ewanc26/wolfram), pinned in `wolfram.ref` and built by `tools/setup-wolfram.sh`. It is the only HTTPS layer.
- **Playback:** [FFmpeg-wiiu](https://github.com/GaryOderNichts/FFmpeg-wiiu), pinned in `ffmpeg.ref` and built by `tools/setup-ffmpeg.sh` as static `libavformat`/`libavcodec`/`libavutil` with networking and protocols disabled.
- **Reference:** [Cobalt](https://github.com/ewanc26/cobalt) for Wii U application conventions only; not a runtime dependency.
- **Separation:** Wolfram integration, Stream.place API, media playback, UI, input, and persistence live in independent modules.

See `docs/DEPENDENCIES.md` for exact versions and dependency policy.

## Build and test

```sh
./tools/setup-wolfram.sh       # checkout and build the pinned HTTP/XRPC dependency
./tools/setup-ffmpeg.sh        # checkout and build the pinned playback libraries
make test                      # host-only parser/playlist tests; no devkitPro needed
make                           # Wii U cross-build
make bundle                    # copy the WUHB and generate a fresh entropy seed
```

`make` writes `lumen.rpx` and `lumen.wuhb` in the repository root. `make bundle` prepares `dist/wiiu/apps/lumen.wuhb` plus `dist/wiiu/apps/lumen/entropy.bin`.

> Build prerequisites and exact toolchain versions are in `docs/DEPENDENCIES.md`. A successful cross-build does not prove emulator or hardware compatibility: it only proves that Lumen, Wolfram and the minimal FFmpeg-wiiu libraries compile and package together. Neither Wolfram nor Lumen playback has been run on hardware in this repository.

## Install

Copy `lumen.wuhb` to `sd:/wiiu/apps/lumen.wuhb` (or use the `dist/` layout from `make bundle`) and launch it from the Wii U HOME Menu with Aroma. On first launch, ensure `sd:/wiiu/apps/lumen/entropy.bin` exists; the bundle target generates it. Installation through the Wii U Homebrew App Store will be considered after a release.

## Controls

Every action is reachable without touch. D-pad or left stick moves focus, **A** opens, **B** goes back, **X** refreshes or closes the keyboard, **Y** opens creator search, **L/R** switch sections, and **+** opens Settings. The GamePad additionally supports taps in the tab strip, lists and on-screen keyboard.

## Known limitations

- **Search is creator search only.** It is a handle-prefix typeahead (`searchActorsTypeahead`). Stream.place has no documented full-text search for videos or streams, so Lumen does not offer one.
- **Videos stop at 40 items.** The Videos list is capped in memory. "Load more" fetches the next page through the cursor, and after 40 items it stops. The list stops auto-refreshing once extra pages are loaded, so restart Lumen to see new uploads at the top.
- **Thumbnails do not load.** Video and live thumbnails are built from `cdn.stream.place`, which does not resolve in public DNS (checked 2026-11-28). Cards fall back to placeholders. No replacement thumbnail source is documented yet.
- **Playback is the documented subset only.** H.264 High/Main video with AAC-LC audio in fMP4 HLS. Opus, HEVC, VP9, AV1, SAMPLE-AES, DRM and MPEG-TS are not supported and are not advertised.
- **Not yet run on hardware.** No Wii U run has been recorded. Every feature is untested on a console until `docs/TESTING.md` says otherwise.
- **No screenshots yet.** Screenshots will come from an emulator or hardware run and will be labelled as such. None have been taken.

## Licence

AGPL-3.0-only. See `LICENSE`, `CONTRIBUTING.md`, and `docs/DEPENDENCIES.md` for third-party notices.
