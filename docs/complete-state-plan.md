# Lumen: protocol code ownership and the path to a complete state

Status: **draft for review. Do not start work from it until it has been reviewed.**

- Written 2026-12-03 from:
  - reading `main` at `65aef6f`
  - Wolfram's public headers at the pinned `892272f`
  - the open issues and PRs on `ewanc26/lumen`
- No code has been moved or written for this document.
- Where a claim comes from a test run, it says which run and where. Everything else is from reading the code.

## Part 1: protocol-level code in Lumen that belongs in Wolfram

### The rule

Ewan's rule is that the OAuth node and any other protocol-level code live in Wolfram, the ATProto SDK in C. Lumen consumes them. This sharpens the existing AGENTS.md line, "do not duplicate Wolfram's HTTP/TLS, JSON, image, validation, retry or error-status functionality".

### OAuth

**Lumen contains no OAuth code today.** It is anonymous, with no sign-in and no tokens. There is nothing to move.

Wolfram already provides the pieces a future sign-in would use:

- `wolfram/oauth.h`
- `wolfram/oauth_pairing.h`, the device-pairing flow for a console without a browser:
  - `wf_oauth_pair_begin_request`
  - `wf_oauth_pair_poll_once`
  - `wf_oauth_pair_run`
- `wolfram/oauth_node.h`, the pairing server. It runs on a host, not on the Wii U.

If sign-in is ever added, Lumen calls these and contains no OAuth logic of its own.

### Inventory

Classification:

- **Move:** protocol-level, so it belongs in Wolfram.
- **Replace:** Wolfram already has an equivalent, so Lumen should call it.
- **Keep:** this is Lumen's own policy, not protocol.

| # | Lumen code | What it is | Wolfram today | Class |
|---|---|---|---|---|
| 1 | `src/api/client.c`: `fetch_json` callers for `place.stream.live.getLiveUsers`, `place.stream.media.getVideoList`, `place.stream.media.getVideo`, `place.stream.live.searchActorsTypeahead`, `place.stream.playback.getLivePlaylist`, `place.stream.playback.getVideoPlaylist` | Hand-written calls to the `place.stream.*` lexicon: NSIDs and parameter names | Generic `wf_xrpc_query_params`; no `place.stream` module (no header mentions it) | **Move** into a typed Stream.place module in Wolfram, for example `wolfram/streamplace_typed.h`, in the style of `video_typed.h` |
| 2 | `src/api/parse.c` (202 lines) and the parsed types in `src/api/models.h` | cJSON parsing of `place.stream` responses, including blob refs (`thumb.ref.$link` and the legacy `cid`) | Typed parsers for `app.bsky`/`com.atproto`, none for `place.stream` | **Move** the lexicon parsing. Lumen keeps its bounded list types (`LUMEN_MAX_VIDEOS`, merge/append) and fills them from Wolfram's typed results |
| 3 | `src/api/urls.c`: `is_unreserved`/`HEX` percent-encoder and the `getProfileCard` URL built as `/xrpc/place.stream.live.getProfileCard?id=` | Hand-built XRPC URL with its own encoder | Wolfram percent-encodes query parameters itself (#311 at the pin). It exposes no "build an XRPC URL" helper | **Move.** Add an XRPC URL builder to Wolfram. Lumen deletes its encoder |
| 4 | `src/playback/player.c:256`: `snprintf("%s/xrpc/%s", api_base, nsid)` | Hand-built XRPC document URL, used as the base for resolving relative HLS URIs | Same gap as row 3 | **Move** to the same builder |
| 5 | `src/api/urls.c`: VOD thumbnail as `https://cdn.bsky.app/img/feed_thumbnail/plain/<did>/<cid>@jpeg` | Building a Bluesky CDN URL | `wolfram/cdn.h` `wf_bsky_cdn_url` **rewrites** an existing CDN URL but cannot build one from a DID and CID | **Move.** Add a builder (DID + CID + preset + format) to `cdn.h`. Lumen calls it |
| 6 | `src/api/client.c` `fetch_range` and `src/api/range_limits.c` | HTTP `Range` request with a 206 check. Lumen has to infer correctness because Wolfram does not expose `Content-Range` | `wf_http_get_with_headers`; no range API; `Content-Range` not exposed | **Move.** Add `wf_http_get_range` to Wolfram, returning and checking `Content-Range`. `range_limits` disappears from Lumen |
| 7 | `src/api/urls.c` `lumen_api_base_url_is_safe`/`lumen_api_join_url` | HTTPS URL validation and path join | `https_only` on the client; no standalone validator | **Move** the generic validator. Lumen keeps only the choice of default base |
| 8 | `src/playback/media_key.c` | "Key is non-blank" check for a streamer DID/handle or AT-URI | `wf_syntax_did_validate`, `wf_syntax_handle_validate`, `wf_syntax_aturi_parse` | **Replace** with Wolfram syntax validation. This is stricter than today's check, so it needs host tests with real keys |
| 9 | `src/api/number_limits.c` | Bounded handling of JSON numbers | Not found in `json.h` | **Moves with row 2.** Bounded parsing belongs to the typed parsers |
| 10 | `src/playback/token_refresh.c` | Recognises Stream.place's signed CDN URLs (`token`/`expires`) and 403 renewal | None | **Decision needed** (see below). Stream.place-specific signing semantics; arguably protocol |
| 11 | `src/playback/hls.c` (682 lines) | HLS/fMP4 playlist parser | None; Wolfram is an ATProto SDK | **Decision needed** (see below) |
| 12 | `src/net/image_cache.c`, `src/net/body_share.c` (#49), `src/playback/player.c` decode, `src/ui/*` | Caching, decoding pipeline, rendering | n/a | **Keep.** Application code |

#### Decision needed: HLS and signed-URL handling (rows 10–11)

HLS is a media protocol, not part of ATProto. Moving `hls.c` into Wolfram would widen Wolfram from "ATProto SDK" to "Stream.place client SDK".

My recommendation:

- Move the Stream.place-specific contract into the Stream.place module from row 1:
  - the playlist XRPC calls
  - the `sid` parameter
  - signed-URL recognition and renewal
- Keep generic HLS/fMP4 parsing in Lumen's `src/playback/`.

Ewan's rule could be read either way, so this is his call.

### Proposed way to move it

Each step is a Wolfram PR first, then a pin bump PR in Lumen that deletes the Lumen copy. Lumen stays buildable at every step. Each Wolfram addition gets Wolfram's own tests; Lumen's host tests for the deleted code are moved to or rewritten in Wolfram, not dropped.

1. **Wolfram: XRPC URL builder and HTTPS URL validator** (rows 3, 4, 7).
   - Smallest step, with no lexicon work.
   - Lumen then deletes its encoder and its hand-built `/xrpc/` strings.
2. **Wolfram: `wf_http_get_range` with `Content-Range`** (row 6).
   - Lumen deletes `range_limits`.
   - This also resolves the "Wolfram's response surface does not expose Content-Range" note in `api/range_limits.h`.
3. **Wolfram: CDN URL builder** (row 5).
4. **Wolfram: typed `place.stream` module** (rows 1, 2, 9, and 10 if agreed).
   - Queries plus bounded parsers for the six NSIDs Lumen uses, plus `getProfileCard`.
   - Only documented, source-verified fields, per AGENTS.md. Anything unknown is recorded in `docs/RESEARCH.md`, not guessed.
   - Lumen's `api/` shrinks to a thin adapter from Wolfram's typed results into Lumen's bounded lists.
5. **Lumen: replace `media_key` with Wolfram syntax checks** (row 8). Can happen at any time.

Before step 4, Wolfram's repository conventions for adding a non-Bluesky lexicon module need checking. Wolfram's own AGENTS.md has not been read for this document.

## Part 2: where Lumen stands

### Exists and has run (Cemu 2.6.0 on macOS; see `docs/TESTING.md`)

- Boot, content discovery, the entropy seed, and TLS to Stream.place. TLS needed Wolfram's CAPATH fix.
- Discover, Live and Videos lists load from the live API (HTTP 200).
- Thumbnails load (HTTP 200).
- Worker placement fixed (#47).
- Duplicate thumbnail downloads removed (#49).

### Exists, host-tested only

- Creator search.
- Settings.
- Video paging ("Load more").
- Playback engine: HLS parse, track selection, retry and renewal policy.
- Input handling.

### Does not work yet

- **Playback in Cemu** stalls at the track playlist request (#45). The master playlist returns; the three-parameter track request never completes on the device side, though it returns 200 on the host. One run crashed with SIGBUS in `SDL_free` during `SDL_RenderPresent`. Not traced.

### Known defects (open issues)

- A/V sync uses independent epochs (#36).
- Live init segments can rotate without being refetched (#35).
- Video details drop view, like and author fields (#32).
- Videos capped at 40 items (#6).
- NV12 chroma indexing fix not yet merged (PR #34).

### Not done at all

- No Wii U hardware run (#9).
- No TLS or entropy confirmation on a console (#17, #18).
- No end-to-end playback run (#8).
- No release, screenshots or `.wuhb` download (#10).
- Release check not settled (#14).

### Open PRs

- #34 NV12
- #37 checkout bump
- #41 Wolfram pin bump
- #44 stall notes
- #46–#49 backend plan steps

## Part 3: what "complete" needs

Proposed definition of complete, within AGENTS.md's viewer-only scope:

> A user installs a released `.wuhb` on a Wii U, browses live streams, videos and creators, and watches a live stream and a VOD with sound in sync, on TV and GamePad, for at least 10 minutes without a crash. They can back out cleanly. Every one of these is recorded as a hardware run in `docs/TESTING.md`.

| Area | Needed for complete | State | Gap |
|---|---|---|---|
| Playback starts | Live and VOD reach first frame | Stalls in Cemu (#45) | **Blocker** |
| Playback correct | Correct colour, A/V in sync, survives init rotation | #34 open; #36, #35 open | Fix and verify |
| Playback endurance | 10+ min live without leak or crash | Never run | Run and measure memory |
| Browsing | Lists, thumbnails, paging, creators, details | Lists and thumbnails OK in Cemu; details missing fields (#32); 40 cap (#6) | Fix #32; decide on #6 |
| Input | GamePad, Pro Controller, Wii Remote, touch, keyboard | Host-tested only | Emulator/hardware pass (#7) |
| Lifecycle | HOME/background/exit under ProcUI via SDL | Not tested | Hardware pass |
| Settings | Persist and apply | Host-tested | Hardware pass |
| Protocol in Wolfram | Part 1 done | Not started | Part 1 steps 1–5 |
| Backend structure | Steps 3 and 5 of `BACKEND_PLAN.md` | Steps 1, 2, 4 in review | Finish |
| Hardware verification | TLS, entropy, every row above | None | #9, #17, #18 |
| Release | Tagged `v1.0.0`, CHANGELOG, `.wuhb`, screenshots | None | #10, #14 |
| Sign-in / chat / follow | — | Not present | **Out of scope unless Ewan decides otherwise** (see open questions) |

## Part 4: order for closing the gap

The order puts the blocker first, keeps every step independently mergeable, and avoids stacking unreviewed branches.

1. **Land what is in review:** #34, #37, #41, #44, #46–#49, in an order that keeps CHANGELOG conflicts small.
2. **Unblock playback (#45).** Narrow down in Cemu first:
   - the request without `sid`
   - the request through Wolfram's public GET
   - the request on the separate media client from #48

   Then take it to hardware, since Cemu's socket layer may be the cause. If the fault is in Wolfram's transport, the fix goes in Wolfram.
3. **Part 1, steps 1–3** (small Wolfram additions and their Lumen deletions). These can run in parallel with step 2: they touch URL and range code, not the stall.
4. **Playback correctness:** #36 (A/V sync) and #35 (init rotation). Verify colour in Cemu.
5. **Part 1, step 4** (typed `place.stream` module). Then fix #32 against the typed fields.
6. **Backend plan steps 3 and 5** (long-lived worker; failure text from `wolfram/failure.h`).
7. **First full hardware pass** (#9, #17, #18, #7, #8). Record every row of Part 3 in `docs/TESTING.md`.
8. **Endurance run** on hardware: 10+ minutes live, with memory use logged.
9. **Release:** settle #14, then screenshots and a `v1.0.0` tag via `tools/release-check.sh` (#10).

## Blockers

- **#45 playback stall.** Nothing about playback can be called working until it is fixed. The cause is not yet known.
- **Hardware access.** Steps 7–9 need runs on Ewan's console. Cemu cannot stand in for networking, timing or GX2 behaviour (Cobalt's AGENTS.md says the same). Hardware is also the only way to confirm TLS and entropy on a console.
- **Wolfram review capacity.** Part 1 adds four or five Wolfram PRs, each needing its own review and release before Lumen can bump its pin.
- **Scope decisions for Ewan** (below). The `place.stream` module's shape depends on the HLS/signed-URL decision.

## Open questions for Ewan

1. HLS parsing and signed-URL renewal: move them to Wolfram, or keep them in Lumen? (Part 1 recommends splitting them.)
2. Does a complete Lumen include sign-in (for example to follow creators or read chat), or does it stay anonymous? AGENTS.md says viewer only. Chat and follow would need authenticated `place.stream` endpoints that have not been researched.
3. Is the 40-item Videos cap (#6) acceptable for 1.0, or should paging go further with a bounded window?
4. Is the definition of complete in Part 3 the right bar, especially the 10-minute endurance run and Wii Remote support?
