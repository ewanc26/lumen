# Lumen — Phase 1 Technical Research

Scope: establish what is actually possible before implementing a native Wii U Stream.place viewing client. All claims below are labelled by evidence strength: **[verified]** (local toolchain/source/docs), **[community]** (community project evidence), or **[inference]** (engineering conclusion).

## 1. Wii U platform and toolchain

### Toolchain [verified]

Installed locally at `/opt/devkitpro` (environment variables are not set in the shell, so use absolute paths or export them in the build):

- devkitPPC r50-1 / GCC 16.1.0
- wut 1.9.1-1, wut-tools 1.3.5-1
- wiiu-curl 8.7.1-4 (mbedTLS backend)
- wiiu-mbedtls 2.28.8-1
- wiiu-sdl2 2.32.10-2, SDL2_image, SDL2_ttf

Standard build path: `wut_rules` Makefile with `-DESPRESSO -mcpu=750 -meabi -mhard-float -D__WIIU__ -D__WUT__`, `wut.specs`, `-lwut`, then `elf2rpl` for `.rpx` and optionally `wuhbtool` for `.wuhb`. CMake wrapper available at `/opt/devkitpro/portlibs/wiiu/bin/powerpc-eabi-cmake`.

Sources: https://github.com/devkitPro/wut, https://devkitpro.org/wiki/portlibs, https://wiiubrew.org/wiki/Homebrew_development_guide

### HTTPS / TLS [verified + inference]

- Initialise `nn::ac::Initialize()`, `nn::ac::Connect()`, then `socket_lib_init()`; use `recv()`/`send()` for raw sockets.
- libcurl 8.7.1 is built against mbedTLS 2.28.8, with HTTP/HTTPS/WS/WSS. TLS 1.0–1.2 are enabled; **TLS 1.3 is not enabled**. TLS-1.3-only origins will fail.
- curl's mbedTLS backend supports `CURLOPT_CAINFO` (PEM/DER file), `CURLOPT_CAINFO_BLOB` (memory), and `CURLOPT_CAPATH` (directory scan). The port was configured with a system CA path under the Wii U system title, but runtime access to that path on hardware is unverified.
- Correct policy: `CURLOPT_SSL_VERIFYPEER=1`, `CURLOPT_SSL_VERIFYHOST=2`, with an app-bundled, refreshable PEM CA bundle passed via `CURLOPT_CAINFO`/`CURLOPT_CAINFO_BLOB`. **Never disable verification.**

Sources: curl 8.7.1 mbedTLS backend source, mbedTLS 2.28.8 config, https://curl.se/docs/caextract.html, https://github.com/wiiu-env/CURLWrapperModule

### Dual-screen [verified]

wut exposes separate TV and DRC framebuffers (`GX2SetTVEnable`, `GX2SetDRCEnable`, `WHBGfxBeginRenderTV`, `WHBGfxBeginRenderDRC`, `WHBGfxSwapBuffer`). Typical targets: TV 1280x720, GamePad 854x480. Decoded frames must be converted/uploaded into GX2 textures; mirroring to both screens has bandwidth cost.

Source: https://wut.devkitpro.org/group__whb__gfx.html

### Video decoding [verified + community]

- wut exposes the hardware H264 decoder (`H264DECOpen`, `H264DECSetBitstream`, `H264DECExecute`, output callbacks) with Baseline 66, Main 77 and High 100 profiles.
- FFmpeg-wiiu demonstrates a working native H264 decoder wrapper. It configures H264/AAC/AC3/MP3 decoders and MOV/H264 demuxers, but **no network protocol, no HLS and no MPEG-TS demuxer in that configuration**. Native decoder output is NV12 and its allocation targets level 4.2 (~38.5 MiB).
- Community players (CaféMP, Moonlight Wii U) show real hardware H264 playback around 720p, but none demonstrate HLS.
- Audio: sndcore2 supports ADPCM/LPCM8/LPCM16 voices; AAC must be decoded to PCM then queued, with A/V sync from timestamps.
- Input: VPAD provides buttons, D-pad, sticks and touch; `nn::swkbd` provides the Wii U software keyboard; `nsyskbd` provides USB keyboards.

Sources: https://github.com/devkitPro/wut, https://github.com/GaryOderNichts/FFmpeg-wiiu, https://github.com/whateveritwas/cafemp

### Playback feasibility [inference]

Native HLS is **not** an off-the-shelf capability. A compliant subset would require: `curl → HLS playlist parser → bounded segment fetcher → TS/fMP4 demux → native H264 decode → NV12→GX2 upload → AAC→PCM → sndcore2 → A/V sync`. H264 baseline/main/high + AAC-LC at 480p/720p is the realistic initial target. HEVC/VP9/AV1, SAMPLE-AES and commercial DRM are not feasible on this stack. Server-side relay/transcode is the lower-risk fallback for arbitrary streams; do not advertise generic "HLS support" without qualifying the exact subset.

## 2. Developer repository conventions [verified]

 surveyed locally: Cobalt v0.20.1, Indigo v0.18.1, Wolfram v0.46.0-13, atmospheric-horizon v0.13.0-7, wiiu-hbas-repo.

- **Cobalt is the direct Wii U reference**: C, devkitPro/WUT, SDL2 + SDL_ttf + SDL_image, dual TV/DRC surfaces, `.rpx`/`.wuhb` + romfs, host tests, AGPL-3.0. Critical detail: SDL2's Wii U video backend owns ProcUI — Cobalt must not call `ProcUIInit`/`ProcUIProcessMessages` itself. WUT also owns `nn::ac` via its socket devoptab; do not double-init AC.
- **Wolfram is the shared protocol stack**: C ABI, C23, curl + mbedTLS, cJSON/libcbor, `wf_xrpc_query`/`wf_http_get_limited`, canonical `wf_status`, CA bundle and TLS RNG hooks, explicit Wii U build path. Its README states the Wii U build compiles and links **but has never been run on hardware** — first real-hardware run is a validation milestone.
- Cobalt pins Wolfram in `wolfram.ref` (v0.48.0 at time of survey); Indigo pins v0.44.2. Builds refuse to package if Wolfram is absent.
- Reusable Cobalt patterns: `src/main.c` frame loop/lifecycle, `src/net/http.c` tokenless HTTPS GET with timeout/redirect/body cap and separate image client, `src/net/net.c` AC ownership, `src/cache/session_store.c` AES-encrypted credentials, `src/app/settings_store.c` whole-file validation, `src/util/paths.c` WUHB-vs-RPX content detection, `src/util/log.c` hardware-friendly sinks, `src/ui/imagecache.c` and `src/input/input.c`.
- Indigo is the 3DS sibling: useful for pure cache/codec separation and two-screen UX patterns, but citro2d/libctru code is not portable to Wii U.
- atmospheric-horizon is Rust/atrium/reqwest for Minecraft/Horizon: conceptually useful only, not a native Wii U base.
- wiiu-hbas-repo contains HBAS package metadata only; relevant at release time.
- House style: AGPL-3.0, semantic tags, buildinfo from `git describe`, `.clang-format`, host tests, honesty labels for host/emulator/hardware verification, centered logo + badges in README.

**Decision:** Lumen should be C, built with WUT rules, rendered with SDL2, and use Wolfram for HTTP/XRPC/JSON. The Stream.place-specific adapter is new work.

### Wolfram public API inspection [verified]

Inspected actual headers in `/Volumes/Storage/Mac/projects/Developer/Git/wolfram/include/wolfram/`:

- `xrpc.h` — `wf_xrpc_client_new/free`, `set_auth`, `set_base_url`, `set_https_only`, `set_max_redirects`, `set_total_timeout_ms`, `set_ca_bundle`, `set_tls_rng`, `set_refresh_handler`; `wf_xrpc_query[_params]`, `wf_xrpc_procedure`, `wf_http_get[_with_headers|_limited|_public]`, `wf_http_post`, async query/procedure with pending handles; `wf_response` with status/body/Location/rate-limit/headers and `wf_response_free`, `wf_response_header`, `wf_xrpc_error`.
- `wolfram.h` — umbrella header including the above plus identity, session, agent, OAuth, websocket, jetstream, sync, validation, rate-limit, retry, CDN, and typed lexicon wrappers.
- `json.h` — `wf_json_canonicalize`, `wf_json_validate` (JSON-Schema subset). General application JSON is cJSON, which Cobalt already includes directly (`<cJSON.h>`); Wolfram pins cJSON v1.7.18.
- `util.h` — `wf_str_dup`, `wf_str_set`, `wf_dup_span`, `wf_ascii_iequals`.
- `syntax.h` — DID/handle/NSID/URI/datetime validation helpers, useful for validating any ATProto-derived identifiers.
- `image.h` — `wf_image_dimensions`, `wf_image_decode_rgba` with bounded max source dimension (2048) and caller-owned RGBA.
- `wiiu.h` — mandatory Wii U entropy provisioning (`wf_wiiu_set_entropy_seed`, `wf_wiiu_rotate_entropy_seed`, `wf_wiiu_commit_entropy_rotation`, `wf_wiiu_entropy_ready`, `wf_wiiu_apply_tls_rng`); signing/key generation and TLS RNG fail closed without a real per-installation seed.
- `retry.h`, `rate_limit.h`, `cdn.h`, `embed.h` may be useful; `video_typed.h` is ATProto-specific and must not be assumed to cover Stream.place.

No Stream.place client exists in Wolfram. Lumen implements its Stream.place client in `src/api/` on top of the public XRPC/HTTP/cJSON APIs and does not duplicate transport, TLS, JSON parsing utilities, image decoding or retry/rate-limit logic already provided by Wolfram. Any genuinely needed gap is documented before extending Wolfram.

### Dependency integrity [decision]

- Required Wolfram release: **v0.48.0**, commit `5fad3c526b79a7c53402bbe207b6d423f773c096` (tagged 2026-11-27). This matches Cobalt's `wolfram.ref` and is a published tag, not a local checkout state.
- Reproducible setup: `tools/setup-wolfram.sh` clones the pinned commit into `external/wolfram`, refuses a dirty or wrong-revision checkout, and builds into `external/wolfram/build-wiiu`. `wolfram.ref` mirrors the pin for humans and CI.
- Wolfram remains independently buildable and consumable by Cobalt/Indigo; Lumen will not modify it unless a narrowly documented need arises, and any change must preserve its public API and existing consumers.
- Local Wolfram checkout during research was `v0.46.0-13-g513349c` and clean; builds must not rely on it. Build from the pinned tag/commit.

## 3. Stream.place API [verified by host-side probes + upstream source, 2026-11-28]

Source of truth: the generated Lexicon/OpenAPI spec in the `streamplace/streamplace` `next` branch and the raw Lexicon JSON files, not cached search results. Public host: `https://stream.place`. `api.stream.place` was not verified as a public host.

### Viewer-relevant endpoints

All XRPC paths are anonymous reads unless noted; parameters are URL query parameters.

| Endpoint | Parameters | Useful response fields |
|---|---|---|
| `GET /xrpc/place.stream.server.getServerTime` | none | `serverTime` (RFC3339) |
| `GET /xrpc/place.stream.config.getEnv` | none | `playbackWorkerUrl`, `gamesEnabled` |
| `GET /xrpc/place.stream.broadcast.getBroadcaster` | none | `broadcaster`, `server`, `admins`, `moqURL` |
| `GET /xrpc/com.atproto.server.describeServer` | none | `did`, `availableUserDomains`, `inviteCodeRequired`, etc. |
| `GET /xrpc/place.stream.live.getLiveUsers` | `limit` (1–100, default 50), `before` (datetime) | `streams[]` with `uri`, `cid`, `author`, `record`, `indexedAt`, `viewerCount` |
| `GET /xrpc/place.stream.live.searchActorsTypeahead` | `q` (prefix), `limit` (1–100) | `actors[]` with `did`, `handle` — prefix only, not full-text |
| `GET /xrpc/place.stream.live.getRecommendations` | `userDID` (required) | `recommendations[]` with `did`, `source` |
| `GET /xrpc/place.stream.live.getProfileCard` | `id` (DID/handle) | binary OG image; candidate profile image |
| `GET /xrpc/place.stream.media.getVideoList` | `repo?`, `limit` (1–100), `cursor` | `videos[]`, `cursor` — global when `repo` omitted |
| `GET /xrpc/place.stream.media.getVideo` | `uri` (AT-URI) | `uri`, `cid`, `author`, `record`, `likeCount`, `viewCounts`, `tracks` |
| `GET /xrpc/place.stream.game.search` | `q`, `limit`, `cursor`, `types` | game/entity search proxied from the games catalog |

`getLiveUsers` has no response cursor. Lumen requests `limit=50`, matching the Lexicon default and the official web hook at pinned commit `dcaae8f5d699ee46880b90ea7ba9ba3cb04289f0` ([hook](https://github.com/streamplace/streamplace/blob/dcaae8f5d699ee46880b90ea7ba9ba3cb04289f0/js/web/src/hooks/use-live-users.ts#L18-L32)); the `before` parameter is Lexicon-documented but implementation-only with `sort=latest`, so Lumen does not claim live pagination.

Playback endpoints (all anonymous; `sid` propagated from playlists):

| Endpoint | Parameters | Body |
|---|---|---|
| `GET /xrpc/place.stream.playback.getLivePlaylist` | `streamer` (required DID/handle), `track?`, `sid?` | HLS master playlist without `track`; media playlist with `track` |
| `GET /xrpc/place.stream.playback.getLiveSegment` | `streamer`, `track`, `seg` (`init.m4s` or `<n>.m4s`), `sid` | `video/mp4` fMP4 segment; `Range` honoured |
| `GET /xrpc/place.stream.playback.getVideoPlaylist` | `uri` (required AT-URI), `track?`, `start?`, `end?`, `sid?` | HLS master/media playlist |
| `GET /xrpc/place.stream.playback.getVideoBlob` | `did`, `cid`, `sid?` | `video/mp4` fMP4 blob; `Range` honoured |

Authenticated/broadcast endpoints exist but are explicitly **out of scope**: `getPlaybackSession`, WHEP, clips, uploads, publish/update/delete, webhooks. Do not implement them in Lumen.

Connectivity: `GET /api/healthz` is public and returns HTTP 200 with an **empty body** (parse status only). Public `/healthz` is the web app shell, not a health endpoint. Lumen joins this rooted path beneath the configured service base URL; only the public `https://stream.place/api/healthz` form was verified, not a path-prefixed self-hosted health URL.

### HLS and media facts [verified]

- Live master: `.../getLivePlaylist?streamer=<encoded DID or handle>` → `#EXT-X-VERSION:7`, `EXT-X-INDEPENDENT-SEGMENTS`, audio tracks `opus` (`track=2`, default NO) and `mp4a.40.2` (`track=3`, default YES), video `CODECS="avc1.640028,mp4a.40.2"` observed at 1920x1080 on `track=1`.
- Live media playlist: same endpoint with `track` and server-generated `sid`; `TARGETDURATION=1`, sliding `MEDIA-SEQUENCE`, `EXT-X-MAP:URI="...seg=init.m4s"`, segments `...seg=<n>.m4s`. The probe note said relative URLs resolve against `https://stream.place`; Lumen implements document-URL resolution (root references use the configured origin, path references replace the XRPC document's last path segment, query-only references replace its query). Origin-relative path references have not been established by a live fixture.
- VOD master: `.../getVideoPlaylist?uri=<encoded AT-URI>` → `EXT-X-VERSION:6`, observed `avc1.64002a`, 1920x1080/60, AAC default. The media playlist's `EXT-X-MAP` and `EXT-X-BYTERANGE` segments point at signed `https://cdn.streamplace.com/blobs/...` URLs, not `getVideoBlob` (corrected 2026-11-28; see section 5).
- Segments/blobs are **fragmented MP4 (`video/mp4`)**, not MPEG-TS. Standard AES-128 encryption was not observed in the probes; do not assume DRM support.
- Thumbnails: the older official dashboard used `https://cdn.stream.place/thumb/<thumb.ref.$link or thumb.cid>`, but that host did not resolve. Current official card helpers at pinned commit `dcaae8f5d699ee46880b90ea7ba9ba3cb04289f0` use `https://cdn.bsky.app/img/feed_thumbnail/plain/<author DID>/<thumb.ref.$link>@jpeg` for VODs and `/api/playback/<user>/stream.jpg?ts=<Date.now()/120000>` for live cards. Both are implementation evidence, not a documented contract. `getProfileCard` remains a documented image endpoint for creator/OG cards.

### Unknowns / do not claim

- Exact `sid` lifetime and eviction; owner `sid` is bound to DID/network and never renewed. Lumen uses the documented `seg` value as a best-effort live dedupe identity and falls back to the full URL when `seg` is absent; this does not infer `sid` renewal.
- `ext=hls.m3u8` appears in the frontend but not in the Lexicon; treat as unknown.
- Track IDs appear stream-specific; select by codec attributes, not fixed IDs.
- `getPlaybackServer` semantics for self-hosted nodes are untested.
- Wii U TLS ciphers/HTTP behaviour, exact codec compatibility, `Range` behaviour, Opus support and C2PA-signed segment metadata are all untested on hardware.
- No emulator or real-hardware verification has been performed for any API or playback claim in this document.

## 4. Feasibility decision

1. **API browsing is feasible now.** Anonymous XRPC reads cover Live, Videos, Creators/basic search, metadata and thumbnails. Search is limited to actor prefix typeahead plus game-entity search; there is no general video/stream full-text search endpoint. The UI must be honest about that.
2. **Playback subset is viable but requires custom native work.** Stream.place's fMP4 HLS fits the Wii U better than TS: FFmpeg-wiiu already enables the MOV demuxer, AAC decoder and `h264_mp4toannexb`, and hardware H264 supports High/level 4.2. Lumen must parse HLS playlists, fetch bounded segments with Wolfram/curl, parse init + `moof`/`mdat`, feed H264 to `H264DEC`, decode AAC to PCM for sndcore2, and upload NV12 frames to GX2/SDL textures.
3. **Explicitly unsupported:** Opus audio (use the AAC-LC track), HEVC/VP9/AV1, WHEP/WebRTC, SAMPLE-AES/commercial DRM, and any claim of generic HLS support. If a stream offers only unsupported variants, show a clear error.
4. **First hardware milestones:** (a) Wolfram HTTPS XRPC + tokenless thumbnail fetch + clean shutdown; (b) VOD fMP4 playback at a conservative resolution; (c) live fMP4 playback with sliding playlists and `sid` refresh. Do not claim any of these work until tested on real hardware.

## 5. Host connectivity log [host-verified, 2026-11-28]

Probed from the developer's macOS host with plain `curl` (anonymous, no credentials, no cookies). Each row is one request; bodies are not stored, and `sid` values are never recorded. This is **host** evidence only. It shows the public API answers these shapes today. It does not show that Lumen's Wii U build can reach them.

| Request (path under `https://stream.place`) | Status | Observed shape |
|---|---|---|
| `GET /api/healthz` | 200 | empty body (as documented) |
| `GET /xrpc/place.stream.server.getServerTime` | 200 | 42-byte JSON |
| `GET /xrpc/place.stream.config.getEnv` | 200 | 22-byte JSON |
| `GET /xrpc/place.stream.live.getLiveUsers?limit=5` | 200 | `streams[]` (5), each with `uri`, `cid`, `author{did,handle}`, `record`, `indexedAt`, `viewerCount` |
| `GET /xrpc/place.stream.media.getVideoList?limit=5` | 200 | `videos[]` (5) plus `cursor` |
| `GET /xrpc/place.stream.media.getVideoList?limit=5&cursor=<cursor>` | 200 | second page, 4 videos |
| `GET /xrpc/place.stream.media.getVideoList?limit=5&repo=<unknown DID>` | 200 | `{"videos":[]}` (empty result) |
| `GET /xrpc/place.stream.live.searchActorsTypeahead?q=a&limit=5` | 200 | `actors[]` (5) with `did`, `handle` |
| `GET /xrpc/place.stream.live.searchActorsTypeahead?q=<no match>&limit=5` | 200 | `{"actors":[]}` (empty result) |
| `GET /xrpc/place.stream.media.getVideo?uri=notauri` | 400 | `{"message": "uri must be a valid AT-URI ..."}` |
| `GET /xrpc/place.stream.playback.getLivePlaylist?streamer=<unknown>` | 400 | error (body not retained) |
| `GET /xrpc/place.stream.playback.getLivePlaylist?streamer=<live DID>` | 200 | master: `EXT-X-VERSION:7`; audio `opus` (track 2) and `mp4a.40.2` (track 3); video `CODECS="avc1.4d402a,mp4a.40.2"` at 1920x1080 |
| `GET ...getLivePlaylist?streamer=<live DID>&track=1&sid=<sid>` | 200 | `application/vnd.apple.mpegurl`; `EXT-X-TARGETDURATION:2`; `EXT-X-MAP` to `getLiveSegment ... seg=init.m4s`; numbered `seg=<n>.m4s` |
| `GET ...getLiveSegment ... seg=init.m4s` (from the map URI) | 200 | `video/mp4`, 696 bytes, `ftyp` box at offset 4 |
| `GET /xrpc/place.stream.playback.getVideoPlaylist?uri=<AT-URI>` | 200 | master with one variant: `avc1.64002a,mp4a.40.2`, 1920x1080, 60 fps, `AUDIO="audio"` |
| `GET /xrpc/place.stream.live.getProfileCard?id=<handle>` | 200 | `image/jpeg`, 1200x630, 47,405 bytes |
| `GET /xrpc/place.stream.playback.getVideoPlaylist?uri=<AT-URI>&track=1&sid=<sid>` (media playlist) | 200 | `application/vnd.apple.mpegurl`; `EXT-X-VERSION:6`, `EXT-X-MAP` and `EXT-X-BYTERANGE` into `https://cdn.streamplace.com/blobs/…mp4?token=…` (signed, not logged) |
| `GET <signed cdn.streamplace.com MAP URL>` with `Range: bytes=0-31` | 206 | `video/mp4`, `Content-Range: bytes 0-31/701`, `ftyp` box; `cdn.streamplace.com` resolves via a CDN CNAME |
| `GET /xrpc/com.atproto.sync.getBlob?did=<DID>&cid=<video thumb cid>` | 401 | `application/json`, auth required for anonymous reads; **not usable for thumbnails** |
| `GET https://cdn.stream.place/thumb/<thumb cid>` | not run | **DNS NXDOMAIN** from the local resolver and from public resolvers 1.1.1.1 and 8.8.8.8 (`dig`, 2026-11-28). The host does not resolve, so the thumbnail URLs Lumen builds cannot load. |
| `GET /xrpc/place.stream.nosuch` (unknown method) | 401 | `{"message": "oauth session not found"}` (unknown routes do not return 404; do not rely on this) |

Source-only follow-up at pinned commit `dcaae8f5d699ee46880b90ea7ba9ba3cb04289f0` (not host-fetched): current official VOD card helpers build `https://cdn.bsky.app/img/feed_thumbnail/plain/<author DID>/<thumb.ref.$link>@jpeg`; current official live cards build `/api/playback/<user>/stream.jpg?ts=<Date.now()/120000>`. The blob is documented as an `image/*` value max 1 MB, but the CDN URL pattern is implementation evidence only. The old `/api/playback/<user>/video/<tid>/thumb.jpg` route referenced in web routes has no matching Go handler at that commit and must not be used.

### What this changes in the research

- The public host is `https://stream.place`. `api.stream.place` was not needed and was not probed further.
- **Resolved source defect, not a device-verified fix:** Lumen had built video and live thumbnails as `https://cdn.stream.place/thumb/<cid>`, and that host does not resolve on public DNS. Source review of `streamplace/streamplace@dcaae8f` found current VOD cards using the Bluesky image CDN with the author DID and blob link, and live cards using the `/api/playback/<user>/stream.jpg` route with a two-minute cache-busting bucket. Lumen now builds those URL shapes. No image request to either source was made in this pass, and no emulator or Wii U run has verified them. `getProfileCard` is the only image endpoint that was fetched successfully in the earlier host probe; it remains a creator/OG card source, not a claimed video/live thumbnail.
- `getVideoList` with `limit=20` returned 9 items plus a cursor. Following the cursor returned 9 items and no cursor. The server can return fewer items than `limit`, so clients must not end paging on a count. Source review later found that a page can be empty and still carry a cursor, when a hosting filter exhausts its scan budget, so paging ends on an absent or unchanged cursor.
- Search is limited to creator handle prefix typeahead. No full-text video or stream search endpoint was observed in the Lexicon or in these probes. Lumen's Search must be described as creator search.
- The observed live H.264 variant (`avc1.4d402a`) and VOD variant (`avc1.64002a`) are within the High/Main profile subset Lumen targets. Opus is advertised alongside AAC on the live master, so track selection must keep choosing AAC.

### Unknowns (not verified)

- Whether the source-derived VOD (`cdn.bsky.app`) and live (`/api/playback/<user>/stream.jpg`) thumbnail URLs are reachable through the Wii U TLS stack, and whether live snapshots exist for the streams Lumen shows. Neither has been fetched from Lumen on a host target, emulator or console. `com.atproto.sync.getBlob` still needs auth.
- `sid` lifetime, eviction and renewal behaviour under long live sessions.
- Behaviour of unknown XRPC methods (401 observed; documented behaviour unknown).
- Whether the signed `cdn.streamplace.com` URLs stay valid for the length of a VOD (token lifetime not documented), and whether Lumen's code path handles absolute CDN URLs. Not tested on any target.
- Whether the public endpoints accept the Wii U TLS stack (TLS 1.2 via mbedTLS, no TLS 1.3). Not tested.
- Whether `getLiveSegment` honours `Range` requests. Section 3 records it as honoured, taken from the Lexicon and frontend notes. Not re-tested in this log, and not tested from Lumen.

## 6. Open questions from the Cobalt backend plan (2026-12-03, code reading only)

- Which core does the SDL main thread run on under Aroma? Cobalt's `util/threadprio.h` says core 1. Lumen's `util/cpu_thread.h` assumes CPU0. Not measured in Lumen yet. See `docs/BACKEND_PLAN.md`, step 1.
- Is concurrent use of one `wf_xrpc_client` from several threads supported? `xrpc.h` documents config snapshots for the async calls only. Lumen currently shares one client across four threads.
