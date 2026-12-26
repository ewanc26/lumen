# Lumen testing and verification status

This file records **where** each class of check ran. Host, emulator and real hardware are deliberately kept separate. No emulator or real Wii U run has been performed at the time of writing.

## Host checks

Command: `make test`

- Runs `tests/test_all.c` with the host C compiler.
- Uses synthetic JSON and HLS fixtures only. Fixtures are labelled in the source and are **not** live Stream.place responses, captures or signed URLs.
- Covers live/video/actor/video-detail parsing, valid empty result arrays, null/missing/wrongly typed optional JSON fields, master/media playlist parsing, relative HTTPS URL resolution, `sid` extraction, AAC-vs-Opus audio track selection, H.264-only variant selection, explicit/relative `EXT-X-BYTERANGE` flags including mixed ranged/non-ranged resource sequences, malformed-input rejection, settings load/save validation including strict numeric and canonical boolean values and unsafe API base URLs, profile-card URL construction and creator thumbnail fallback selection, source-derived VOD/live thumbnail URL construction and live snapshot backfill, pure refresh/backoff scheduling including tick wraparound and failed-load retry transitions, creator-search debounce and failure backoff including tick wraparound, request/response identity matching for late creator-search and creator-video replies, complete creator-query clearing when a query is deleted to empty, creator DID usability before a video request starts, the thumbnail dimension budget (not the Wolfram decode itself), SDL-free thumbnail slot reuse including empty/failed/stale priority and least-recently-used eviction across tick wraparound, bounded failed-image retry transitions and delays including decode-failure accumulation and tick wraparound, bounded controller-handle bookkeeping including instance ID 0, player section switching from the watched tab, creator keyboard focus reset, SDL-free VOD duration formatting across the hour boundary and buffer-truncation rejection, TV sidebar hint geometry that ends above the global hint bar, status-pill geometry that clears the sidebar on TV and keeps the DRC keyboard row, dynamic header width bounds, and SDL-free input state reset and independent source tracking.
- Does not require devkitPro. It does use the cJSON source from the pinned Wolfram checkout, so run `./tools/setup-wolfram.sh` first if that checkout is absent.
- The host test binary rebuilds when a Lumen or pinned cJSON header changes, not just when a `.c` file changes.
- `make setup-host`, and `make setup` with no devkitPro variables, verify the pinned Wolfram and FFmpeg checkouts without building Wii U libraries. Normal builds still refuse an unconfigured toolchain.

Final overnight-batch state on local `main` at `8ee17d1`, verified locally on macOS, 2026-11-28: `make test` reported 993 checks, 0 failures. That total includes the earlier 637-check suite plus new checks for HLS URL resolution without truncation, `seg`-based live dedupe identity, joined/revalidated API URLs, conflicting navigation buttons, bounded ellipsize measurements, quality-enum wrap, settings save validation, `Video on TV` visibility, both-screen keyboard hints, player footer clock strings, player status geometry inputs, UI content geometry and shared list-count constants.

Verification follow-up on local `main` at `220d7c2`, verified locally on macOS, 2026-11-28: `make test` reported 1017 checks, 0 failures. This adds SDL-free locks for TV sidebar item, list row, card thumbnail/text, keyboard panel/query and player area/footer rectangles; `clang --analyze` on `src/ui/layout.c` was clean.

Thumbnail-source branch (`fix/video-thumbnail-source`), verified locally on macOS, 2026-11-28: `make test` reported 1101 checks, 0 failures, including the redaction, CA-expiry and CA-cadence checks. A local devkitPPC cross-build exited 0 with no compiler warnings and produced `lumen.rpx` and `lumen.wuhb`. These are source-derived URL-shape checks only: no image was fetched from `cdn.bsky.app` or the live snapshot route, and no emulator or Wii U hardware run was performed.

Live-retry branch (`fix/live-retry-backoff`), verified locally on macOS, 2026-11-28: `make test` reported 1122 checks, 0 failures, including the redaction, CA-expiry and CA-cadence checks. A local devkitPPC `make -j2` produced `lumen.rpx` and `lumen.wuhb` with 0 compiler warnings. New host checks cover the pure 1/2/4/8 s capped delay, terminal status classification and signed-CDN-only `403` renewal eligibility. Upstream evidence is source-only (live playlist sliding, session rules and issue #1386). No emulator or Wii U playback run was performed, so slow-network recovery on target remains unverified.

Live-page branch (`fix/live-list-page-size`), verified locally on macOS, 2026-11-28: `make test` reported 1126 checks, 0 failures, including the redaction, CA-expiry and CA-cadence checks. A local devkitPPC `make -j2` produced `lumen.rpx` and `lumen.wuhb` with 0 compiler warnings. The new synthetic fixture checks that a 51-stream response is bounded at the source-derived 50-stream limit. No live request, emulator or Wii U run was performed.

NV12 conversion branch (`fix/nv12-chroma-index`), verified locally on macOS, 2026-11-29: both pinned-checkout scripts exited 0, `make test` reported 1148 checks, 0 failures, including the redaction, CA-expiry and CA-cadence checks, and a clean devkitPPC `make -j2` produced `lumen.rpx` and `lumen.wuhb` with 0 compiler warnings. The new host fixture checks that adjacent columns share one packed U,V pair and that adjacent luma rows share one chroma row. No decoded stream, emulator or Wii U run was performed.

Earlier local verification on macOS, 2026-11-28: 637 checks, 0 failures (includes Videos paging-append checks, the page-size invariant, the SDL-free UI layout checks for rows, exact tab taps, keyboard buttons, clamped touch coordinates, settings tap directions, UTF-8 initials and ellipsis truncation, profile-card URL construction/encoding checks, shared search/header/list geometry checks, TV hint row ordering and non-overlap with the global bar, status-pill clearance from TV sidebar hints and unchanged DRC placement, valid empty-result parsing, null/wrongly typed optional-field fixtures, mixed ranged/non-ranged playlist fixture, refresh/backoff and creator-search scheduling, DID-shaped request identity matching, full query-clear state transitions, and DID usability checks, SDL-free VOD duration formatting including the hour boundary and truncation rejection, thumbnail dimension-budget checks, bounded failed-image retry timing, bounded controller state bookkeeping, player section-switching rules, keyboard focus reset, header width bounds, strict numeric and canonical boolean settings rejection, API base URL safety, focus input reset, and independent input source tracking).

Clean-clone check, 2026-11-28, commit `e29da98460ffb09106894c6f091f1acb059ea44b`: the branch was cloned from the local repository into an empty scratch directory with a clean working tree. `./tools/setup-wolfram.sh`, `./tools/setup-wolfram.sh --check-only` and `./tools/setup-ffmpeg.sh` all exited 0. `make test` exited 0 with 101 checks and 0 failures. `make -j8` exited 0 with 0 compiler warnings and produced `lumen.rpx` (3,495,846 bytes) and `lumen.wuhb` (8,994,496 bytes). This was not run from GitHub, because the branch has not been pushed (see CI status below).

## Cross-build checks

Commands:

```sh
export DEVKITPRO=/opt/devkitpro
export DEVKITPPC=/opt/devkitpro/devkitPPC
export PATH=/opt/devkitpro/devkitPPC/bin:$PATH
./tools/setup-wolfram.sh --check-only
./tools/setup-ffmpeg.sh --check-only
make
```

Verified locally on macOS, 2026-11-28 with devkitPPC r50-1 / GCC 16.1.0 and wut 1.9.1:

- Wolfram checkout verified clean at `5fad3c526b79a7c53402bbe207b6d423f773c096`.
- FFmpeg-wiiu checkout verified clean at `24997bdb3e5a3bc666f05e1497b0c102390f9ae0`; static `libavformat`/`libavcodec`/`libavutil` installed under `external/ffmpeg-build/install`.
- All Lumen C sources compile without warnings under the cross toolchain flags currently in `Makefile`.
- `lumen.elf`, `lumen.rpx` and `lumen.wuhb` are produced.
- The WUHB includes the bundled font, CA and licence files from `romfs/`.
- `make bundle` produces `dist/wiiu/apps/lumen.wuhb` and a 64-byte `dist/wiiu/apps/lumen/entropy.bin`.

UI layout branch (`fix/ui-layout-polish`), 2026-11-28: both pinned-checkout scripts
exited 0, `make test` reported 180 checks with 0 failures, and `make -j2` rebuilt
`lumen.rpx` and `lumen.wuhb` with no compiler warnings. This verifies that the new
layout module, keyboard changes, creator/tab dispatch, touch clamping, settings input,
navigation cleanup and live text-scale switch compile and package; it does not verify
rendered output, touch input or playback on hardware.

Creator thumbnails branch (`feat/creator-profile-thumbnails`), 2026-11-28: both
pinned-checkout scripts exited 0, `make test` reported 199 checks with 0 failures, and
`make -j2` rebuilt `lumen.rpx` and `lumen.wuhb`. This verifies that the URL helper and
its use in creator search compile and package; it does not verify that `getProfileCard`
responds from the Wii U TLS stack or that the returned image renders on hardware.

Header/list overlap branch (`fix/header-list-overlap`), 2026-11-28: `make test`
reported 209 checks with 0 failures and `make -j2` rebuilt both packages. This verifies
that the shared search-field and list-top helpers compile and that their bounds leave
room for a title and at least two cards; it does not verify the rendered frames.

Empty results branch (`fix/empty-api-results`), 2026-11-28: `make test` reported 219
checks with 0 failures and `make -j2` rebuilt both packages. This verifies that empty
synthetic JSON arrays parse successfully and that malformed arrays still fail; no live
response or hardware run was used.

Loader backoff branch (`fix/loader-backoff`), 2026-11-28: `make test` reported 226
checks with 0 failures and `make -j2` rebuilt both packages. This verifies the pure
scheduling rule and that the app compiles with failure timestamps; it does not measure
real network retries on a device.

Bounded thumbnails branch (`fix/bounded-thumbnail-decode`), 2026-11-28: `make test`
reported 231 checks with 0 failures and `make -j2` rebuilt both packages with the
pinned Wolfram image API linked. This verifies the dimension policy and compilation;
it does not exercise `wf_image_decode_rgba` with a hostile image on hardware.

Player navigation branch (`fix/player-section-switching`), 2026-11-28: `make test`
reported 237 checks with 0 failures and `make -j2` rebuilt both packages. This
verifies the pure next-section rule and that the player uses it; it does not verify
button behaviour on a controller.

Keyboard reset branch (`fix/keyboard-focus-reset`), 2026-11-28: `make test` reported
239 checks with 0 failures and `make -j2` rebuilt both packages. This verifies the
pure reset helper and all four keyboard-open call sites compile; it does not verify
controller input on a device.

Header clipping branch (`fix/creator-header-clipping`), 2026-11-28: `make test`
reported 242 checks with 0 failures and `make -j2` rebuilt both packages. This
verifies the shared header-width bounds and that dynamic titles use them; it does
not measure rendered text on a device.

Strict settings branch (`fix/settings-strict-numbers`), 2026-11-28: `make test`
reported 278 checks with 0 failures and `make -j2` rebuilt both packages. This
verifies that malformed numeric files restore defaults; no settings file from a
console was used.

API URL safety branch (`fix/api-base-url-safety`), 2026-11-28: `make test` reported
304 checks with 0 failures and `make -j2` rebuilt both packages. This verifies the
pure URL validator and that settings/startup use it; it does not prove the log file
on a console is free of user-entered secrets from older builds.

Input focus branch (`fix/input-background-reset`), 2026-11-28: `make test` reported
346 checks with 0 failures and `make -j2` rebuilt both packages. This verifies that
the SDL-free reset clears held/pressed/touch state while preserving a pending quit,
and that both Wii U focus events call it; it does not verify SDL event delivery or
controller behaviour on a console.

Input source branch (`fix/input-source-separation`), 2026-11-28: `make test` reported
388 checks with 0 failures and `make -j2` rebuilt both packages. This verifies the
pure source-bit state transitions, including independent D-pad, keyboard, left-stick
and right-stick holds; it does not verify SDL event delivery or a controller.

Thumbnail retry branch (`fix/thumbnail-retry-backoff`), 2026-11-28: `make test`
reported 412 checks with 0 failures and `make -j2` rebuilt both packages. This
verifies the bounded delay and due-check rules, including tick wraparound and an
exhausted retry count; it does not exercise network failures or image decodes on
a console.

Controller devices branch (`fix/controller-device-open`), 2026-11-28: `make test`
reported 437 checks with 0 failures and `make -j2` rebuilt both packages. This
verifies the bounded controller bookkeeping without SDL; it does not prove that a
Wii U controller opens, generates events or remains connected on hardware.

Parser guards branch (`fix/parse-null-guards`), 2026-11-28: `clang --analyze`
reported no warnings for `src/api/parse.c`, `make test` reported 471 checks with
0 failures, and `make -j2` rebuilt both packages without warnings. This verifies
that optional null/wrongly typed fields leave destinations empty in synthetic
fixtures; it does not use live API responses.

SDL_image cleanup branch (`fix/img-init-cleanup`), 2026-11-28: `make test`
reported 471 checks with 0 failures and `make -j2` rebuilt both packages without
warnings. This is a source/build verification of startup cleanup only; there is
no host or console test that forces a partial SDL_image initialisation failure.

Immediate timeout branch (`fix/immediate-timeout`), 2026-11-28: `make test`
reported 471 checks with 0 failures and `make -j2` rebuilt both packages without
warnings. The host suite does not link the Wolfram XRPC client, so this verifies
the Lumen boundary compiles and that settings behaviour remains intact; it does
not observe request deadlines on a console.

Creator query lifecycle branch (`fix/creator-query-lifecycle`), 2026-11-28:
`make test` reported 479 checks with 0 failures and `make -j2` rebuilt both
packages without warnings. This verifies the SDL-free request-identity guard and
the build of the loader/clear-path changes; it does not exercise keyboard input
or in-flight requests on a console.

Creator search backoff branch (`fix/creator-search-backoff`), 2026-11-28:
`make test` reported 488 checks with 0 failures and `make -j2` rebuilt both
packages without warnings. This verifies the SDL-free debounce and retry rules,
including tick wraparound; it does not observe network failures or retries on a
console.

Creator open selection branch (`fix/creator-open-selection`), 2026-11-28:
`make test` reported 490 checks with 0 failures and `make -j2` rebuilt both
packages without warnings. This verifies DID-shaped request matching and the
build of the selection-order guard; it does not exercise rapid taps or loader
timing on a console.

Empty creator DID branch (`fix/creator-empty-did`), 2026-11-28:
`make test` reported 493 checks with 0 failures and `make -j2` rebuilt both
packages without warnings. This verifies the SDL-free DID usability rule and the
build of the opener guard; it does not exercise parsed creator records on a
console.

Long duration branch (`fix/long-duration-format`), 2026-11-28:
`make test` reported 514 checks with 0 failures and `make -j2` rebuilt both
packages without warnings. This verifies the SDL-free M:SS/H:MM:SS boundary and
buffer-rejection rules; it does not render card metadata on a console.

TV hint overlap branch (`fix/tv-hint-overlap`), 2026-11-28:
`make test` reported 526 checks with 0 failures and `make -j2` rebuilt both
packages without warnings. This verifies the SDL-free sidebar/hint-bar geometry,
including row order and the clear gap; it does not render either TV screen on a
console.

Keyboard hint branch (`fix/keyboard-hints-visible`), 2026-11-28:
`make test` reported 637 checks with 0 failures and `make -j2` rebuilt both
packages without warnings. This verifies the SDL-free rule that keyboard hints
owned the DRC hint bar only while the keyboard was open; the later
`fix/keyboard-both-screens` branch changed this rule so the keyboard and its
hints appear on both screens. Neither branch rendered the hint bar on a console.

Bundle message branch (`fix/bundle-entropy-message`), 2026-11-28:
`make -j2` rebuilt both packages without warnings. Running `make bundle` twice
printed the creation message only on the first run, and the SHA-256 of
`dist/wiiu/apps/lumen/entropy.bin` was identical after both runs. This verifies
the local packaging message and seed preservation; it does not install or run
the bundle on a console.

Strict boolean settings branch (`fix/strict-boolean-settings`), 2026-11-28:
`make test` reported 633 checks with 0 failures and `make -j2` rebuilt both
packages without warnings. This verifies the SDL-free canonical `0`/`1` parser
and whole-file rejection for both boolean keys.

Host-safe setup branch (`fix/setup-host-only`), 2026-11-28: with `DEVKITPRO`
and `DEVKITPPC` unset and a host-only `PATH`, `make setup-host` and `make setup`
both exited 0 after verifying the pinned checkouts; `make test` still reported
597 checks with 0 failures, while `make` still failed with the expected
DEVKITPRO error. `make -n setup` with both variables set invoked both setup
scripts without `--check-only`, and `make -j2` rebuilt both packages without
warnings. This is host and cross-build verification only.

Thumbnail decode backoff branch (`fix/thumbnail-decode-backoff`), 2026-11-28:
`make test` reported 597 checks with 0 failures and `make -j2` rebuilt both
packages without warnings. This verifies the SDL-free failure accumulation, cap
and success-only clearing; it does not decode an image on a console.

Thumbnail cache eviction branch (`fix/thumbnail-cache-eviction`), 2026-11-28:
`make test` reported 586 checks with 0 failures and `make -j2` rebuilt both
packages without warnings. This verifies the SDL-free slot-selection priority
and tick-wraparound safety; it does not exercise SDL textures or the worker
thread on a console.

Byte-range recompute branch (`fix/byterange-implicit-recompute`), 2026-11-28:
`make test` reported 577 checks with 0 failures and `make -j2` rebuilt both
packages without warnings. This verifies the SDL-free playlist parser result for
a mixed ranged/non-ranged sequence; the downloader now keeps that parsed value.
It does not fetch a live playlist.

TV status pill branch (`fix/tv-status-pill-overlap`), 2026-11-28:
`make test` reported 566 checks with 0 failures and `make -j2` rebuilt both
packages without warnings. This verifies the SDL-free status-pill geometry,
including TV sidebar clearance and the DRC keyboard row; it does not render a
status message on a console.

Refresh failure retry branch (`fix/refresh-failure-retry`), 2026-11-28:
`make test` reported 552 checks with 0 failures and `make -j2` rebuilt both
packages without warnings. This verifies the SDL-free failed-load state
transition and its ten-second retry boundary; it does not run the loader thread
on a console.

Creator empty-query branch (`fix/creator-empty-query-clear`), 2026-11-28:
`make test` reported 544 checks with 0 failures and `make -j2` rebuilt both
packages without warnings. This verifies the SDL-free query-clear state
transition; it does not drive the on-screen keyboard on a console.

Controller ID zero branch (`fix/controller-zero-id`), 2026-11-28:
`make test` reported 532 checks with 0 failures and `make -j2` rebuilt both
packages without warnings. This verifies that SDL instance ID 0 can be found,
deduplicated and removed; it does not exercise a physical controller on a console.

### Overnight hardening batch (2026-11-28)

All entries below were verified on the host with `make test` and cross-built with
`env DEVKITPRO=/opt/devkitpro DEVKITPPC=/opt/devkitpro/devkitPPC PATH=/opt/devkitpro/devkitPPC/bin:$PATH make -j2`.
Every cross-build exited 0 and produced `lumen.rpx` and `lumen.wuhb`; each branch
was committed locally and fast-forwarded into local `main`. Nothing was pushed,
and `origin/main` remained at `8eed820`. The baseline before this batch was
`983b71d` with 637 checks and 0 failures. Host fixtures remain synthetic and
labelled; no live Stream.place response, emulator or Wii U hardware was used.

- `fix/thumbnail-dimensions-snapshot` (`438c350`): 646 checks, 0 failures.
- `fix/text-cache-victim` (`9998e84`): 652 checks, 0 failures.
- `fix/focus-scroll-clamp` (`6662ecf`): 666 checks, 0 failures.
- `fix/image-fit-policy` (`efb3456`): 690 checks, 0 failures.
- `fix/rng-thread-safety` (`7a4c3c3`): 766 checks, 0 failures.
- `fix/json-number-caps` (`81acb44`): 785 checks, 0 failures.
- `fix/range-body-length` (`0e3e653`): 797 checks, 0 failures.
- `fix/playback-key-usable` (`6462113`): 802 checks, 0 failures.
- `fix/hls-line-limit` (`10343f6`): 807 checks, 0 failures.
- `fix/log-rotation` (`dd32b7f`): 815 checks, 0 failures.
- `fix/hls-url-resolution` (`c793524`): 848 checks, 0 failures.
- `fix/live-segment-identity` (`e198e31`): 870 checks, 0 failures.
- `fix/api-url-join` (`66ac266`): 893 checks, 0 failures.
- `fix/profile-card-base-safety` (`5145f91`): 898 checks, 0 failures.
- `fix/nav-direction-guard` (`03bcb23`): 902 checks, 0 failures; `clang --analyze` on `src/ui/layout.c` clean.
- `fix/ellipsize-speedup` (`7201e94`): 908 checks, 0 failures; `clang --analyze` on `src/ui/layout.c` clean.
- `fix/settings-enum-assumption` (`4cc2f5a`): 957 checks, 0 failures; `clang --analyze` on `src/storage/settings.c` clean.
- `fix/off-tv-playback-setting` (`24545fb`): 965 checks, 0 failures; `clang --analyze` on `src/ui/layout.c` clean.
- `fix/keyboard-both-screens` (`846cd46`): 965 checks, 0 failures; `clang --analyze` on `src/ui/layout.c` clean.
- `fix/player-status-footer` (`b6bb802`): 973 checks, 0 failures; `clang --analyze` on `src/ui/duration.c` clean.
- `fix/dead-ui-helpers` (`7840302`): 973 checks, 0 failures.
- `fix/ui-geometry-constants` (`d2dc129`): 978 checks, 0 failures; `clang --analyze` on `src/ui/layout.c` clean.
- `fix/settings-save-validation` (`8ee17d1`): 993 checks, 0 failures; `clang --analyze` on `src/storage/settings.c` clean.
- `refactor/ui-geometry-helpers` (`220d7c2`): 1017 checks, 0 failures; `clang --analyze` on `src/ui/layout.c` clean.

The host checks cover pure logic and synthetic fixtures only. The player status
and elapsed-clock paths are verified by the pure duration formatter and the
cross-build; the SDL drawing call itself was not exercised on a console.

A cross-build proves compilation and packaging only. It does **not** prove that SDL windows render, HTTPS works, thumbnails decode, or media plays on a console. The same commands are declared in `.github/workflows/ci.yml`, but that workflow has not been observed running on GitHub at the time of writing.

### CI status

Not green. An earlier branch push to `github.com/ewanc26/lumen` was refused on 2026-11-28 because the OAuth token lacks the `workflow` scope and that branch changes `.github/workflows/ci.yml`. The UI layout branch does not change CI configuration, but its push was also refused on 2026-11-28: the `gh` credential helper could not read the local GitHub config (`Operation not permitted`) and no token was available to this session, so no pull request was opened and CI has not run for it. The CI image is now pinned by manifest digest `sha256:04bab308c032848c1ca5a09c02b4aaa4d505efd7996aab05b9a4eb15231b2868`, verified from Docker Hub tag metadata and the registry manifest SHA-256 on 2026-11-28. `actions/checkout` and `actions/upload-artifact` are pinned to commit SHAs resolved from their upstream `v4` tags on 2026-11-28. Push triggers cover `main`, `feat/**`, `fix/**`, `docs/**`, `ci/**`, `chore/**` and `test/**`. Its portlibs (wiiu-sdl2, SDL2_image, SDL2_ttf, wiiu-curl) have not been independently checked against that image, and the workflow has not been observed running on GitHub.

## Host API probes

Live endpoint probes are recorded with dates and status codes in `docs/RESEARCH.md` section 5. They are **host** evidence from a macOS machine, not Wii U evidence.

## Emulator

Emulator: **Cemu 2.6.0** (x86_64 build under Rosetta on an Apple M4 Mac, macOS, 2026-11-30). Build tested: `lumen.rpx` from a dirty tree at `acdfa31` (built 2026-11-29; not a clean release build).

- Setup needed outside the repo: the RPX staged in a folder with its romfs files and a generated 64-byte `entropy.bin`, copied into Cemu's SD folder at `sdcard/wiiu/apps/lumen/`. Without the romfs files Lumen logs `content root: not found`, and without the seed it refuses to enable HTTPS and exits. Both are real startup checks, not emulator bugs. Later builds keep the rotating seed in `entropy.state` beside it, so the folder must be writable.
- Result: Lumen boots, finds its content, starts the Stream.place API client and reaches `lumen running`. It opens on the Discover tab; there is no sign-in step, because Stream.place browsing and playback are anonymous.
- Rendered: a Cemu window screenshot supplied by the developer shows the Discover screen drawn with the sidebar, header and hint bar. Its body reads "Nothing available right now. Press X to retry.", which is the empty state after the failed requests, not live content. A later capture attempt by the agent failed for lack of screen-recording permission.
- Failing on emulator: every network loader fails with `TLS verification failed` (error 28) on the first request, then retries every 10 s (`RETRY_MS`) reporting `out of memory` (error 2) — paced, not a tight loop. Host check: `stream.place` verifies against the bundled `romfs/cacert.pem` (return code 0, Let's Encrypt YR2 chain), so the bundle is not the cause; the failure is inside Cemu's emulated HTTPS path and is not yet diagnosed. Wolfram logs the libcurl error string to stderr, which Cemu does not surface. Certificate verification was not disabled to get past it.

- Diagnostic attempt (2026-11-30): a `make LUMEN_WOLFRAM_STDERR=1` build (emulator-only, off by default, may write raw URLs) redirected stderr to `wolfram-stderr.log`. The health request still failed with `TLS verification failed`, yet the file stayed empty, so the redirect does not capture Wolfram's error line under Cemu. Cemu's own log shows only `Attempt connect to 169.197.143.158:443` (the correct address for stream.place) before the failure.
- Server side: `stream.place` accepts TLS 1.2 (ECDHE-RSA-AES128-GCM-SHA256) and TLS 1.3 (probed with OpenSSL), so the server is not refusing the handshake.
- The later `out of memory` results come from Wolfram's query builder, which returns `WF_ERR_ALLOC` when `curl_easy_init()` returns NULL (`external/wolfram/src/transport/xrpc.c`). This is a hypothesis from reading the source, not yet confirmed.
- **Root cause of the TLS failure (emulator, 2026-12-01):** libcurl 8.7.1 (mbedTLS 2.28.8) on this build has a compiled-in CA directory. Its mbedTLS backend loads that CApath whenever verification is on, and fails the whole setup with CURLE 77 (`CURLE_SSL_CACERT_BADFILE`) when the directory is missing, even when a CA file or blob is supplied. Source: curl `lib/vtls/mbedtls.c` at `curl-8_7_1`, lines ~436–460. Emulator probe, `make LUMEN_TLS_PROBE=1`, with CAPATH set to NULL: CA file and in-memory blob both complete the handshake (HTTP 405 for the probe's HEAD request); no CA gives 60 as expected. Setting CAPATH to an empty string did not help, because curl stores it as non-NULL.
- Production impact: Wolfram sets only `CURLOPT_CAINFO` (`external/wolfram/src/transport/xrpc.c:840`) and never clears CAPATH, so Lumen's real requests still fail with 77. The fix belongs in Wolfram (clear CAPATH when a CA bundle is set) or in the Wii U curl build. Lumen cannot reach the curl handle through Wolfram's public API. Not patched: the pinned Wolfram checkout must stay clean.
- No real Wii U hardware run has been performed.

## Real Wii U hardware

Not tested. In particular, the following remain unverified on hardware:

- SDL2 TV/GamePad window creation and foreground/background transitions.
- Wolfram TLS through the bundled CA bundle and per-installation entropy seed.
- XRPC reads, thumbnail fetch/decode and settings persistence.
- Any audio or video playback path: HLS fetches, the AVIO buffer, `h264_wiiu` decoding, AAC/PCM output, SDL textures and A/V synchronisation.

## Logs and privacy

Runtime logs are written under `sd:/wiiu/apps/lumen/lumen.log` when the SD card is available. Lumen never logs bearer tokens, credentials or full signed URLs. Redact logs before sharing them in an issue.

DEBUG lines are compiled in by default (`LUMEN_DEBUG_LOG=1`; build with `LUMEN_DEBUG_LOG=0` to strip them). They cover XRPC and HTTP requests, playlist and media chunk sizes, thumbnail fetches and loader start and finish. URLs are logged through `lumen_redact_url`, which keeps the scheme, host and path and replaces the query with `[query]`. `make test` fails if a log call formats a token, `sid`, URL or body value (`tests/check_log_redaction.py`). Lengths and counts are allowed.

When `lumen.log` passes `LUMEN_LOG_MAX_BYTES` (256 KiB) it is moved to `lumen.log.old`, and the previous `.old` file is replaced. Changing `LUMEN_DEBUG_LOG` needs `make clean` first, because the build does not track that flag.

## Production path after the Wolfram fix (emulator, 2026-12-01)

Cemu 2.6.0 on macOS, default build (no probe, no stderr capture), Wolfram pinned to `bc1fe4c` (`ewanc26/wolfram` PR #307, which clears CURLOPT_CAPATH when a CA bundle is set). The Wolfram static library was rebuilt from that pin for the Wii U target.

- Health check: `ok`. The TLS failure is gone.
- Live list: first request returned HTTP 200 with 12,789 bytes; thumbnail GETs returned HTTP 200 (about 109 KB each).
- Still failing: after those first successes, later live and videos loads fail with `out of memory` (WF_ERR_ALLOC), 7 live and 5 videos failures in one run. Thumbnail traffic overlaps the failures. The cause is not diagnosed: suspect heap exhaustion from image buffers, or `curl_easy_init()` returning NULL in the query builder. Open issue.
- Not verified: rendered Discover content (thumbnails and rows) on screen, playback, or any Wii U hardware run.

## Heap investigation of the videos/live `out of memory` (emulator, 2026-12-01)

Debug heap probes (`src/util/heap.c`, `mallinfo()`, Wii U only) were run in Cemu on the default build. Findings:

- The failing loads are not general heap exhaustion. At the failing points the allocator still reports about 17 MB free.
- Free memory is badly fragmented: about 33,000 free chunks by the first decodes, against about 3,000 at startup. An allocation the size of a whole request can fail even with 17 MB free. Fragmentation is the leading suspect, not confirmed.
- Each thumbnail decode runs Wolfram's `wf_image_decode_rgba` (`external/wolfram/src/image.c`), which loads the full-size source with `stbi_load_from_memory` and then downscales. That transient peaks about 8.8 MB above baseline. A 360x202 result was decoded from a source that size.
- After the decode returns, in-use memory is still about 8.7 MB higher than before it. The SDL texture adds only about 0.3 MB. The retained memory therefore comes from the Wolfram decode side, not from SDL. Not yet diagnosed: a leak inside `stbi`, or an allocation Wolfram does not release.
- Consequence: the full-size decode is the main source of fragmentation and growth. The fix belongs in Wolfram's decoder (downscale during decode, or release the source buffer), or in a smaller source size.

Not done: no mitigation shipped. Multi-core placement (pinning the decode and network workers to separate Wii U cores through wut's `OSCreateThread` affinity flags) would replace SDL's thread creation for those workers and has not been started.

## Multi-core workers and decode placement (emulator, 2026-12-01)

Thumbnail fetch and decode now run on a worker pinned to CPU1 (`LUMEN_CORE_DECODE`), and API loads run on a worker pinned to CPU2 (`LUMEN_CORE_NETWORK`), through `src/util/cpu_thread.c`. The main thread stays on CPU0 for drawing and input. The Wii U build uses coreinit `OSCreateThread` with affinity flags; host builds fall back to SDL threads. The decode moved from the main thread into the worker, which uploads the texture on the main thread.

- Verified in Cemu 2.6.0: the worker threads report `running on core 1` and `running on core 2` in `lumen.log`, and thumbnails still load (HTTP 200).
- Not fixed: the `out of memory` failures continue. One 80 s run logged 37 of them, against 12 in the earlier run. That run also made more requests, so the change alone cannot explain the difference. Free memory is still fragmented (about 32,000 chunks) with about 8.5 MB free. In-use memory rose to about 37 MB during uploads.
- Not verified: performance gain, Wii U hardware, or whether core pinning changes behaviour on a real console.

## Query encoder fix (emulator, 2026-12-01)

Lumen pinned to Wolfram `892272f` (ewanc26/wolfram#311). Default build, Cemu 2.6.0 on macOS, 100 s run, no probe, no diagnostics.

- Out-of-memory results: 0 (previously 15 to 50 per 90 s run).
- Live list loads: 4 successful. Videos list loads: 4 successful. Thumbnail fetches (stream.jpg) return HTTP 200.
- Cause: Wolfram's `curl_easy_escape` returned NULL for some short inputs on the Wii U libcurl build, surfacing as `WF_ERR_ALLOC`. Wolfram now encodes query parameters itself, matching curl's output for the inputs checked.
- Not verified: Wii U hardware, video playback on screen, rendered thumbnails.

## Playback in Cemu: open investigation (2026-12-01)

Scope: emulator only. Lumen's live and videos lists now load in Cemu 2.6.0 (see the query encoder entry above). Opening a stream reaches playback, and the failure below is what stops it.

- Opening a live stream starts playback. The master playlist request (one parameter) returns HTTP 200 with 819 bytes.
- The track playlist request (three parameters: `streamer`, `track`, `sid`) is sent from the playback thread and then waits in the Wii U socket `poll` for a response that does not arrive in Cemu. It was reproduced three times.
- The same request returns HTTP 200 with 2,495 bytes on the host, through the same Wolfram and encoder code, in about 0.5 s.
- Serializing all Lumen XRPC calls did not change the result, so the stall is not a clash between Lumen's threads. Wolfram creates a fresh curl handle per request, so there is no shared handle.
- Lumen's RNG counter is atomic, so the TLS random source is not the cause.
- The decoder passes AddressSanitizer on real thumbnails at 240, 360 and 1000 px.
- Cemu has also crashed with `signal 10` (SIGBUS) in `SDL_free` during `SDL_RenderPresent` in one run. That crash has not been traced to a cause, and no frame reached the playback buffers before the stall.
- Open: whether Cemu's network emulation drops the response for this connection, or whether the request differs in some way from the single-parameter requests that work. Not verified on Wii U hardware.

### Thread placement and media client, Cemu 2.6.0, 2026-12-03

Cemu 2.6.0 on macOS, default build, Wolfram `892272f`. Each run lasted about 90 s, left on the opening screens with no input. A second Cemu instance ran alongside.

- **Steps 1+2 combined** (local test build of #47 and #48 before the placement fix):
  - Log lines: `thread main on core 1, priority 16`, `lumen-images on core 1, priority 16` and `lumen-load on core 2, priority 16`.
  - The thumbnail worker shared the main thread's core and priority. This matches the note in Cobalt's `util/threadprio.h`.
  - Thumbnails were fetched through the separate media client (HTTP 200), and live and video lists loaded (HTTP 200).
  - Each thumbnail URL was fetched twice, once per screen's image cache.
- **Step 1 with the placement fix** (#47; workers avoid the creator's core and run 4 priority steps lower):
  - Log lines: `main on core 1, priority 16`, `lumen-images on core 0, priority 20` and `lumen-load on core 2, priority 20`.
  - Lists and thumbnails loaded with HTTP 200. There were no errors, warnings or out-of-memory results.
- **Not verified:**
  - Playback, so the playback worker's placement was not observed.
  - Frame timing.
  - Wii U hardware. The main thread's core on a real console is still unmeasured.

### Shared thumbnail bodies, Cemu 2.6.0, 2026-12-03

Cemu 2.6.0 on macOS, default build of `feat/shared-image-bodies`, based on `main` without the step 1 placement change. Wolfram `892272f`. About 90 s on the opening screens with no input.

- 12 thumbnail loads completed across the TV and GamePad caches.
- 8 thumbnail downloads went to the network. In the earlier run on `main`, every load was a download.
- 4 loads were served from the other screen's download (`thumbnail body shared`).
- No errors, warnings or out-of-memory results.
- The log redacts URLs, so it does not show which thumbnails the 4 unshared downloads were for.
- Not verified: Wii U hardware, rendered output and memory use.
