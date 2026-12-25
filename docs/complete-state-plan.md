# Lumen: protocol code ownership and the path to a complete state

Status: **draft for review. Do not start work from it until it has been reviewed.**

- Written 2026-12-03 from:
  - reading `main` at `65aef6f`
  - Wolfram's public headers at the pinned `892272f`
  - the open issues and PRs on `ewanc26/lumen`
- No code has been moved or written for this document.
- Where a claim comes from a test run, it says which run and where. Everything else is from reading the code.
- Revised after Ewan's decision: **a complete Lumen has parity with Stream.place, including sign-in and the authenticated features** (following creators, reading and sending chat, likes, VOD comments). See "Authenticated features" below.
- Stream.place source cited for `place.stream.*` lexicons is `streamplace/streamplace` at `dcaae8f5d699ee46880b90ea7ba9ba3cb04289f0`, the commit `docs/RESEARCH.md` already pins. Lexicon files were read from that commit with `gh api`; nothing was called on a live server for this revision.

## Part 1: protocol-level code in Lumen that belongs in Wolfram

### The rule

Ewan's rule is that the OAuth node and any other protocol-level code live in Wolfram, the ATProto SDK in C. Lumen consumes them. This sharpens the existing AGENTS.md line, "do not duplicate Wolfram's HTTP/TLS, JSON, image, validation, retry or error-status functionality".

### OAuth

**Lumen contains no OAuth code today.** It is anonymous, with no sign-in and no tokens. There is nothing to move, and sign-in has to be built, which is now in scope (see "Authenticated features").

Wolfram already provides the pieces sign-in would use:

- `wolfram/oauth.h`
- `wolfram/oauth_pairing.h`, the device-pairing flow for a console without a browser:
  - `wf_oauth_pair_begin_request`
  - `wf_oauth_pair_poll_once`
  - `wf_oauth_pair_run`
- `wolfram/oauth_node.h`, the pairing server. It runs on a host, not on the Wii U.

Lumen calls these and contains no OAuth logic of its own. Whether Stream.place's authorisation server accepts the device-pairing flow has **not been verified**. See "Authenticated features".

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

#### Decided: HLS and signed-URL handling (rows 10–11)

**Ewan's decision (2026-12-03, delegated to the advisor while he is away): follow the split.**

- Move the Stream.place-specific contract into the Stream.place module in Wolfram (the row 1 module):
  - the playlist XRPC calls
  - the `sid` parameter
  - signed-URL recognition and renewal (row 10)
- Keep generic HLS/fMP4 parsing (row 11, `hls.c`) in Lumen's `src/playback/`. HLS is a media protocol, not ATProto, and Wolfram stays an ATProto SDK.

Ewan's rule could be read either way. This split is the reading he chose. If he disagrees, he can reverse it when he is back.

### Proposed way to move it

Each step is a Wolfram PR first, then a pin bump PR in Lumen that deletes the Lumen copy. Lumen stays buildable at every step. Each Wolfram addition gets Wolfram's own tests; Lumen's host tests for the deleted code are moved to or rewritten in Wolfram, not dropped.

1. **Wolfram: XRPC URL builder and HTTPS URL validator** (rows 3, 4, 7).
   - Smallest step, with no lexicon work.
   - Lumen then deletes its encoder and its hand-built `/xrpc/` strings.
2. **Wolfram: `wf_http_get_range` with `Content-Range`** (row 6).
   - Lumen deletes `range_limits`.
   - This also resolves the "Wolfram's response surface does not expose Content-Range" note in `api/range_limits.h`.
3. **Wolfram: CDN URL builder** (row 5).
4. **Wolfram: typed `place.stream` module** (rows 1, 2, 9, and 10 — decided, see above). Includes the `sid` parameter and signed-URL recognition and renewal. Generic HLS/fMP4 parsing stays in Lumen.
   - Queries plus bounded parsers for the six NSIDs Lumen uses, plus `getProfileCard`.
   - Only documented, source-verified fields, per AGENTS.md. Anything unknown is recorded in `docs/RESEARCH.md`, not guessed.
   - Lumen's `api/` shrinks to a thin adapter from Wolfram's typed results into Lumen's bounded lists.
5. **Lumen: replace `media_key` with Wolfram syntax checks** (row 8). Can happen at any time.

Before step 4, Wolfram's repository conventions for adding a non-Bluesky lexicon module need checking. Wolfram's own AGENTS.md has not been read for this document.

## Authenticated features (parity with Stream.place)

Ewan's decision: a complete Lumen matches Stream.place, so it signs in and supports the authenticated features. The inventory below is from the `place.stream` lexicons at the pinned commit. "Auth" means the lexicon says a session is required. Where the lexicon says nothing, the cell says "not stated".

### Scope conflict with AGENTS.md

AGENTS.md says Lumen is a **viewer only**: "no broadcasting, uploading, or stream creation". Parity with Stream.place is broader than viewing. The authenticated `place.stream` surface also includes broadcasting, uploads, publishing and moderation.

Proposed split, for Ewan to confirm:

- **In scope for parity:** sign-in, following, reading and sending chat, likes, VOD comments, and the signed-in view of the viewer's own account.
- **Out of scope, unless AGENTS.md changes:** broadcasting (`getPlaybackSession` for the owner's pre-live stream, WHEP, ingest, `startLivestream`), uploads and video management (`createUpload`, `publishVideo`, `updateVideo`, `deleteVideo`, drafts), moderation and gates, multistream, webhooks, and server/admin settings.

AGENTS.md has to change before any of the out-of-scope items land. The change is a decision for Ewan, not for this document.

### Authenticated endpoints and records (in scope)

| Feature | Lexicon | Kind | Auth | Notes |
|---|---|---|---|---|
| Is A following B | `place.stream.graph.getFollowingUser` (`userDID`, `subjectDID`) → `follow` | query | not stated | Source-verified shape. Whether it needs a session is not stated. |
| Follow a creator (write) | none in `place.stream` | — | — | **Not researched.** The likely route is an `app.bsky.graph.follow` record in the viewer's repo. Not checked against the node. |
| Chat message (send) | `place.stream.chat.message` record | record in the sender's repo | yes, via `com.atproto.repo.createRecord` | Required fields: `text`, `createdAt`, `streamer`. `text` is at most 3000 bytes and 300 graphemes. |
| Chat read | none found in the lexicon | — | — | **Not researched.** No `place.stream.chat` query or subscription was found. The read path (a subscription, a firehose or a per-streamer query) is unknown. |
| Chat profile, access and gates | `place.stream.chat.profile`, `chat.access`, `chat.gate` records | records | — | `chat.access` rules decide who may chat per streamer. Lumen only needs to honour the result of these; it can't tell from the lexicon how a viewer sees a denial. |
| Pinned chat message | `place.stream.chat.pinnedRecord` | record | — | Read-side display. Not researched. |
| Like a video or comment (write) | `place.stream.like` record | record | yes, via repo write | The `subject` shape is not yet read. |
| Like count (read) | `place.stream.getLikes` (`subject`, `cursor`, `limit` ≤ 100) → `likes`, `count` | query | not stated | Source-verified shape. |
| VOD comment (write) | `place.stream.vod.comment` record | record | yes, via repo write | Gating via `place.stream.vod.gate`. |
| VOD comments (read) | `place.stream.vod.getComments` (`video`, `cursor`, `limit` ≤ 100) → `comments` | query | not stated | Source-verified shape. |
| Session for playback of own pre-live stream | `place.stream.playback.getPlaybackSession` | query | **yes** | Owner-only. Belongs to broadcasting, so it is out of scope under the split above. |
| Blob fetch | `com.atproto.sync.getBlob` | query | **yes** (observed 401 when anonymous; `docs/RESEARCH.md`) | Not used by thumbnails today. |
| Repo writes | `com.atproto.repo.createRecord`, `putRecord`, `deleteRecord` | procedures | yes | Standard ATProto. Wolfram's XRPC procedures and `wf_xrpc_procedure` should cover them. Not yet exercised. |

Lexicon permission set: `place.stream.authFull` is a full-access permission set listing every collection above and the broadcast and moderation ones. **Lumen should not request it.** It should request only the collections the in-scope features write (`place.stream.chat.message`, `place.stream.like`, `place.stream.vod.comment`, and a follow record if that is the route). How a client asks for a narrower permission set has **not been researched**.

### What Wolfram already has for this

- `wf_xrpc_client_set_auth`, `wf_xrpc_client_set_refresh_handler`, `wf_xrpc_procedure`, and async query/procedure handles (from `docs/RESEARCH.md` section 2).
- `wolfram/oauth.h` and `wolfram/oauth_pairing.h` for sign-in (see OAuth above).
- An identity and session surface, listed in the umbrella header (`wolfram.h`). The exact headers and whether they fit a Stream.place session are **not checked**.
- `wf_wiiu_*` entropy provisioning. Credential storage still needs an encrypted-at-rest design: AGENTS.md says "never store credentials in plaintext". Wolfram's session encryption, if any, has not been checked.

### Work to add, in order

These steps come after Part 1's Wolfram moves and before the hardware pass.

1. **Research (no code):** finish the "Not researched" rows above. Read the `place.stream.chat` read path, the `like` and `vod.comment` subject shapes, the auth requirements for `getLikes` and `getComments`, and the scopes the authorisation server offers. Record the results in `docs/RESEARCH.md`, source-verified only.
2. **Wolfram: sign-in on Wii U.** Check that the device-pairing flow works with Stream.place's authorisation server. If it does not, decide between Wolfram work and a different flow. Test on the host first.
3. **Wolfram: credential storage.** Encrypted at rest, with a Wii U–appropriate key. Decide whether it lives in Wolfram or Lumen; the rule says Wolfram unless it is UI or policy.
4. **Lumen: signed-in state.** Sign-in screen, sign-out, token refresh through `set_refresh_handler`, and a signed-out fallback that keeps browsing working.
5. **Lumen: follow, like, chat read and send, VOD comments.** Each one a separate PR. Each one uses Wolfram's typed records once Part 1 step 4 exists, and says in its PR which environment it was verified in.

### Not yet researched (blocks the work above)

- The chat read path. This is the biggest unknown; chat is not usable without it.
- How a follow is written, and whether Stream.place's node indexes `app.bsky.graph.follow`.
- Auth requirements for `getLikes` and `vod.getComments`.
- The `like` and `vod.comment` subject shapes.
- Which scopes the authorisation server issues, and how a client requests a subset of `authFull`.
- Whether the device-pairing flow works with Stream.place's authorisation server.
- How the signed-in user's own account state is read (profile, follows) in the viewer.
- Whether the rate limits and abuse controls on chat and likes affect the viewer's behaviour, and what the viewer should show when they trigger.

Nothing in this section has been run against a live authenticated account. Every feature here starts unverified in every environment.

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
- Video details dropped view, like and author fields (#32). The parser keeps them now; no screen shows them yet.
- Videos capped at 40 items (#6). **Accepted for 1.0 as a bounded starting point.** Parity means the cap is not the final limit; see "Paging window" below.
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

Proposed definition of complete, now including parity with Stream.place for the in-scope features:

> A user installs a released `.wuhb` on a Wii U, browses live streams, videos and creators, and watches a live stream and a VOD with sound in sync, on TV and GamePad, for at least 10 minutes without a crash. They can back out cleanly. They can sign in, follow a creator, like, read and send chat, and comment on a VOD, and sign out. Every one of these is recorded as a hardware run in `docs/TESTING.md`.

Broadcast, uploads and moderation are not part of this definition until Ewan decides they are (see open question 2).

| Area | Needed for complete | State | Gap |
|---|---|---|---|
| Playback starts | Live and VOD reach first frame | Stalls in Cemu (#45) | **Blocker** |
| Playback correct | Correct colour, A/V in sync, survives init rotation | #34 open; #36, #35 open | Fix and verify |
| Playback endurance | 10+ min live without leak or crash | Never run | Run and measure memory |
| Browsing | Lists, thumbnails, paging, creators, details | Lists and thumbnails OK in Cemu; detail fields parsed (#32) but not shown; 40 cap (#6) | Show the details; 40 cap accepted for 1.0; paging window for parity (see "Paging window") |
| Input | GamePad, Pro Controller, Wii Remote, touch, keyboard | Host-tested only | Emulator/hardware pass (#7) |
| Lifecycle | HOME/background/exit under ProcUI via SDL | Not tested | Hardware pass |
| Settings | Persist and apply | Host-tested | Hardware pass |
| Protocol in Wolfram | Part 1 done | Not started | Part 1 steps 1–5 |
| Backend structure | Steps 3 and 5 of `BACKEND_PLAN.md` | Steps 1, 2, 4 in review | Finish |
| Hardware verification | TLS, entropy, every row above | None | #9, #17, #18 |
| Release | Tagged `v1.0.0`, CHANGELOG, `.wuhb`, screenshots | None | #10, #14 |
| Sign-in | Session, token refresh, sign-out, signed-out browsing still works | Not present | Research, Wolfram pairing check, credential storage, Lumen screens (Authenticated features, steps 1–4; Part 4, steps 9–10) |
| Follow, likes, chat read/send, VOD comments | Each works signed in, against documented endpoints | Not present; chat read path unresearched | See "Authenticated features" |
| Broadcast, uploads, moderation | Out of parity scope under AGENTS.md's viewer-only rule | Not present | **Needs Ewan's decision and an AGENTS.md change first** |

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
5. **Part 1, step 4** (typed `place.stream` module, now including the `sid` contract and signed-URL renewal from row 10). The typed module has to carry the detail fields that #32 added to the parser. Then the paging window (see "Paging window").
6. **Backend plan steps 3 and 5** (long-lived worker; failure text from `wolfram/failure.h`).
7. **First full hardware pass** (#9, #17, #18, #7, #8). Record every row of Part 3 in `docs/TESTING.md`.
8. **Endurance run** on hardware: 10+ minutes live, with memory use logged.
9. **Authenticated research** (see "Authenticated features"): finish the "Not researched" items and record them in `docs/RESEARCH.md`. This can start now, with no code.
10. **Sign-in and the authenticated features** (Authenticated features, steps 2–5). Each is verified on host, then in Cemu where possible, then on hardware. Note that sign-in on the console is a hardware question as well.
11. **Release:** settle #14, then screenshots and a `v1.0.0` tag via `tools/release-check.sh` (#10). Release waits for parity, or Ewan narrows the definition.

## Blockers

- **#45 playback stall.** Nothing about playback can be called working until it is fixed. The cause is not yet known.
- **Hardware access.** Steps 7–9 need runs on Ewan's console. Cemu cannot stand in for networking, timing or GX2 behaviour (Cobalt's AGENTS.md says the same). Hardware is also the only way to confirm TLS and entropy on a console.
- **Wolfram review capacity.** Part 1 adds four or five Wolfram PRs, each needing its own review and release before Lumen can bump its pin.
- **Chat read path (unresearched).** Chat cannot reach parity until this is known. Research may show the Stream.place node offers no documented read path for chat, which would be an upstream gap, not something Lumen can work around.
- **Device-pairing sign-in (unverified).** If Stream.place's authorisation server does not accept Wolfram's pairing flow, sign-in on the Wii U needs a different approach, and that is more Wolfram work.
- **AGENTS.md scope rule.** Parity with Stream.place is broader than "viewer only". Broadcast, uploads and moderation stay blocked until AGENTS.md changes.
- **Scope decisions still open for Ewan** (below): broadcast, uploads and moderation under AGENTS.md, and the 1.0 parity feature list. The HLS/signed-URL split is decided.

## Paging window (parity beyond the 40-item cap)

Accepted for 1.0: the Videos list stays at the current bounded 40 items (#6). Parity means browsing must go further. The design below is a plan, not built.

- `getVideoList` is cursor-paged. `docs/RESEARCH.md` records that the server can return fewer items than `limit`, and that a page can be empty with a cursor, so paging ends on an absent or unchanged cursor, never on a count.
- Keep a **bounded window** of at most `W` resident items, not an unbounded list. `W` is a constant, sized from memory measurements in the endurance run, not guessed now.
- Moving forward past the window drops the oldest page from memory and keeps the cursor for the window's start. Moving back re-fetches from a stored cursor. Cursors are kept per page boundary, so the stored set stays small.
- The UI shows the position in the window, not a total count, because the server does not give one.
- Failure: if a cursor is rejected or a page fails, the window keeps its current items and shows a retry. It does not fall back to the 40-item list silently.
- Host tests cover the window arithmetic and cursor handling with labelled fixtures. Real paging is verified in Cemu, then on hardware, with the environment named in `docs/TESTING.md`.

This sits in Part 4 after the typed `place.stream` module (step 5) and before the endurance run.

## Open questions for Ewan

1. **Answered (2026-12-03, delegated):** HLS and signed-URL renewal split as recommended. See the Decided section in Part 1.
2. **Answered by Ewan:** a complete Lumen has parity with Stream.place, including sign-in and the authenticated features. **Still open:** does parity include broadcast, uploads and moderation? AGENTS.md currently excludes them ("viewer only"). This document assumes no, pending Ewan's answer and an AGENTS.md change.
3. **Answered (2026-12-03, delegated):** the 40-item Videos cap is acceptable for 1.0 as a bounded starting point. Parity needs a bounded paging window that can go further. See "Paging window".
4. **Answered (2026-12-03, delegated):** the definition of complete in Part 3 is the right bar, including the 10-minute endurance run, with the signed-in row added.
5. **Still open:** which parity features are required for 1.0? Chat read, chat send, follows, likes and VOD comments are all listed. Confirm the list, or say which can slip to a later release.
