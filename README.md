<p align="center">
  <img src="docs/logo.svg" alt="Lumen" width="200">
</p>

<p align="center">
  <a href="https://github.com/ewanc26/lumen/actions/workflows/ci.yml"><img src="https://github.com/ewanc26/lumen/actions/workflows/ci.yml/badge.svg" alt="CI"></a>
  <a href="https://github.com/ewanc26/lumen/releases/latest"><img src="https://img.shields.io/github/v/release/ewanc26/lumen?sort=semver" alt="Latest release"></a>
  <a href="LICENSE"><img src="https://img.shields.io/github/license/ewanc26/lumen?label=licence" alt="AGPL-3.0"></a>
  <a href="https://github.com/sponsors/ewanc26"><img src="https://img.shields.io/github/sponsors/ewanc26?logo=githubsponsors&logoColor=white&label=sponsors" alt="Sponsor"></a>
</p>

# Lumen

An unofficial, community-developed [Stream.place](https://stream.place) viewer for the Nintendo Wii U.

Lumen brings Stream.place discovery and viewing to the Wii U. It is a **viewing client only**: it does not broadcast, upload or create streams.

> Lumen is an independent community project. It is not endorsed by, affiliated with, or officially connected to Nintendo or Stream.place. No Nintendo or Stream.place logos or branding assets are used.

## Status

**Early development. Not yet run on a Wii U or an emulator.**

The app foundation, API browsing screens, a bounded H.264/AAC fMP4 playback engine, host tests and the Wii U cross-build exist. Nothing has been run on an emulator or real console, so no feature is yet verified on hardware. Progress and what each check covered are recorded in [`docs/TESTING.md`](docs/TESTING.md). Live API responses are logged in [`docs/RESEARCH.md`](docs/RESEARCH.md).

### Implemented

- Discover, Live, Videos, Creators and Settings screens, with thumbnail, cursor-paging and empty-result code paths. The Live list is bounded at 50 streams, matching the upstream documented default; Videos paging ("Load more") is host-tested only.
- Creator search: handle-prefix typeahead through `place.stream.live.searchActorsTypeahead`, with creator cards using the documented `getProfileCard` endpoint as an image fallback.
- Playback engine for the H.264 + AAC-LC fMP4 HLS subset, with bounded buffering, capped live-failure backoff and signed-CDN URL renewal after an expired-token `403`. Host-tested parsing, track selection and retry policy only.
- D-pad, keyboard, both sticks and touch input are wired into the current screens. Directions from each source are tracked independently, held state is cleared on Wii U focus transitions and tracked controller removal, and game controllers are opened at startup and on hotplug. The creator keyboard shows the query and has D-pad/touch page, delete and close controls; A opens a creator result, Y opens search, and Settings uses L/R or tap halves for values with A for actions. Text-size changes apply to both screens immediately. Controller opening, event delivery and reachability of every control have not been checked on a device.

### Known limitations

- **Search is creator search only.** It is a handle-prefix typeahead. Stream.place has no documented full-text search for videos or streams, so Lumen does not offer one.
- **Videos stop at 40 items.** "Load more" fetches the next page through the cursor, then stops at the in-memory cap to bound RAM use. Periodic refresh still fetches the first page and merges new uploads into the list without dropping the extra pages; this is host-tested only. Tracked in [#6](https://github.com/ewanc26/lumen/issues/6).
- **Video and live thumbnail loading is not verified on an emulator or console.** Lumen no longer builds the dead `https://cdn.stream.place/thumb/<cid>` URL (NXDOMAIN on 2026-11-28). From the current upstream card helpers at `streamplace/streamplace@dcaae8f`, VOD thumbnails use `https://cdn.bsky.app/img/feed_thumbnail/plain/<author DID>/<blob link>@jpeg`, and live cards use `/api/playback/<user>/stream.jpg?ts=<two-minute bucket>` under the configured API base. These are source-derived patterns, not a documented Stream.place contract; the host and target-device paths have not been tested here. Creator cards still use the documented `getProfileCard` endpoint. Tracked in [#5](https://github.com/ewanc26/lumen/issues/5).
- **Playback is the documented subset only.** H.264 video (Main or High profile) with AAC-LC audio in fMP4 HLS. Opus, HEVC, VP9, AV1, SAMPLE-AES, DRM and MPEG-TS are reported as unsupported and are never advertised.
- **Playback recovery is host-tested only.** Live transport, `404` and `5xx` failures retry a bounded number of times through a fresh playlist; session/auth failures stay terminal because Lumen is anonymous and does not mint owner playback sessions. Expired signed CDN URLs trigger a bounded renewal, but no emulator or console run has confirmed target behaviour. Tracked in [#8](https://github.com/ewanc26/lumen/issues/8) and [#11](https://github.com/ewanc26/lumen/issues/11).
- **Not yet run on hardware.** No Wii U run is recorded. Every feature is untested on a console until [`docs/TESTING.md`](docs/TESTING.md) says otherwise. Tracked in [#9](https://github.com/ewanc26/lumen/issues/9).
- **No screenshots yet.** Screenshots will come from an emulator or hardware run and will be labelled as such. Tracked in [#10](https://github.com/ewanc26/lumen/issues/10).
- **No release yet.** There is no `v*` tag or GitHub release, so there is no `.wuhb` to download. Tracked in [#10](https://github.com/ewanc26/lumen/issues/10).

Open issues are listed under [Issues](https://github.com/ewanc26/lumen/issues).

## API

Lumen uses only the documented viewer endpoints under `place.stream.*`. Each one is defined in the upstream Lexicons at [`streamplace/streamplace/lexicons`](https://github.com/streamplace/streamplace/tree/main/lexicons/place/stream), and the parameters Lumen sends match those definitions. Endpoints are listed with probe results in [`docs/RESEARCH.md`](docs/RESEARCH.md).

## Architecture

- **Language and runtime:** C on devkitPro/WUT, with SDL2 for dual-screen rendering.
- **HTTPS and XRPC:** [Wolfram](https://github.com/ewanc26/wolfram), pinned in `wolfram.ref` and built by `tools/setup-wolfram.sh`. It is the only HTTPS layer.
- **Playback:** [FFmpeg-wiiu](https://github.com/GaryOderNichts/FFmpeg-wiiu), pinned in `ffmpeg.ref` and built by `tools/setup-ffmpeg.sh`. Only `libavformat`, `libavcodec` and `libavutil` are built, with networking and protocols disabled.
- **Reference:** [Cobalt](https://github.com/ewanc26/cobalt) for Wii U application conventions. It is not a runtime dependency.
- **Separation:** the Stream.place API (`src/api`), playback (`src/playback`), UI, input and storage are separate modules.

Exact versions and dependency policy are in [`docs/DEPENDENCIES.md`](docs/DEPENDENCIES.md).

## Install

Copy `lumen.wuhb` to `sd:/wiiu/apps/lumen.wuhb`, or use the `dist/` layout from `make bundle`. Launch it from the Wii U HOME Menu with Aroma. On first launch, make sure `sd:/wiiu/apps/lumen/entropy.bin` exists; `make bundle` creates one only when absent and preserves an existing seed. It refuses one that is under 64 bytes or is not a readable file, and packages nothing; delete a short seed and run it again.

`entropy.bin` only starts a new install. The app then keeps its own seed in `sd:/wiiu/apps/lumen/entropy.state`, which `make bundle` never creates, so copying `dist/` onto the card again does not replace it. It refuses to start if that file is too short or unreadable (or, with no such file, its `.tmp` is), or the next seed cannot be saved. For a save failure, check that the card is not locked or full, and leave the seed files where they are. To replace a damaged seed, delete `entropy.state`, `entropy.state.tmp` and `entropy.bin` on the card and `dist/wiiu/apps/lumen/entropy.bin`, then run `make bundle` and copy `dist/` again. Keep `dist/` private, and do not copy either seed file to another console.

No release has been published yet. When one is, its `.wuhb` will be attached to the GitHub release.

## Settings

Settings are kept in `sd:/wiiu/apps/lumen/lumen-settings.conf`, written when you change one. If lumen cannot use the file (damaged, unreadable, cut off or from a newer version) it runs on the defaults and says so on screen until the file is replaced. The first change you then make keeps the old file as `lumen-settings.conf.bak` (`.bak2` and so on up to `.bak9`; with all of them taken, the change is not saved). A hand-written file needs a `version=1` line and an `api_base` line ending in a newline.

## Logs and debugging

Lumen writes its log to `sd:/wiiu/apps/lumen/lumen.log` when the SD card is available. Lines are tagged `ERROR`, `WARN`, `INFO` or `DEBUG`.

- **DEBUG** lines are on by default. They cover XRPC and HTTP requests, their status and sizes, playlist and media chunk sizes, thumbnail fetches and loader start and finish. Build with `LUMEN_DEBUG_LOG=0` to strip them. Changing that flag needs `make clean` first.
- **Redaction:** URLs appear with their query string replaced by `[query]`. Tokens, `sid` values and signed URLs are never written. `make test` enforces this.
- **Rotation:** when the log passes `LUMEN_LOG_MAX_BYTES` (256 KiB), it moves to `lumen.log.old`, and the previous `.old` file is replaced.

When you report a problem, attach the log after checking it for anything you consider private.

## Build and test

```sh
make setup-host                # host-only: checkout and verify pinned sources
make test                      # host tests, log-redaction, CA and release-script checks (needs python3, openssl, git, bash)

export DEVKITPRO=/opt/devkitpro
export DEVKITPPC=/opt/devkitpro/devkitPPC
make setup                     # build the pinned Wolfram and playback libraries
make                           # Wii U cross-build: lumen.rpx and lumen.wuhb
make LUMEN_DEBUG_LOG=0 clean all   # cross-build without DEBUG log lines
make bundle                    # copy the WUHB and create an entropy seed if absent
```

`make setup-host`, `make setup` without a configured toolchain and `make test` need no devkitPro; they verify the pinned checkouts without building Wii U libraries. `make` writes `lumen.rpx` and `lumen.wuhb` to the repository root. `make bundle` prepares `dist/wiiu/apps/lumen.wuhb` and `dist/wiiu/apps/lumen/entropy.bin`.

A successful cross-build proves that Lumen, Wolfram and the minimal FFmpeg-wiiu libraries compile and package together. It does not prove that anything runs on an emulator or console.

## Controls

Every action is reachable without touch. Arrow keys, the D-pad or either stick moves focus, **A**/Enter opens, **B**/Escape goes back, **X** refreshes or closes the keyboard, **Y** opens creator search, **L/R** switch sections, and **+** or **M** opens Settings. The GamePad also supports taps in the tab strip, lists and on-screen keyboard. Keyboard, D-pad and stick directions remain independent if more than one is held.

## Contributing

Read [`CONTRIBUTING.md`](CONTRIBUTING.md) first. Open an issue before large changes, and use the issue templates. Security problems go through a private advisory, not a public issue.

## Licence

AGPL-3.0-only. See [`LICENSE`](LICENSE). Third-party licences are listed in [`docs/DEPENDENCIES.md`](docs/DEPENDENCIES.md).
