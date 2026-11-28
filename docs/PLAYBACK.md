# Lumen playback scope and status

## Verified source facts

Stream.place playback endpoints return HLS playlists whose segments are **fragmented MP4**, not MPEG-TS. The host-side probes recorded in `docs/RESEARCH.md` observed:

- Live master playlists with audio renditions for Opus and AAC-LC (`mp4a.40.2`), and H.264 video signalled as `avc1.4d402a` (Main profile, level 4.2) at 1920x1080 in the 2026-11-28 probe.
- Live media playlists with `EXT-X-MAP:URI="...init.m4s"` and numbered `.m4s` segments plus a server-generated `sid`.
- VOD master playlists for `getVideoPlaylist` (observed `avc1.64002a`, High profile, 1920x1080 at 60 fps). Their media playlists point `EXT-X-MAP` and `EXT-X-BYTERANGE` segments at signed `https://cdn.streamplace.com/blobs/…mp4?token=…` URLs, **not** at `getVideoBlob`. The 2026-11-28 probe returned the init range as `206` with `Content-Range` and `video/mp4`. Signed URLs are never logged or recorded.

Source review of `streamplace/streamplace` at pinned commit `dcaae8f5d699ee46880b90ea7ba9ba3cb04289f0` adds these token facts (not a claim about the deployment's flags):

- VOD media playlists are signed at render time. Expiry is `now + 24h + 2 × full track duration`, with 24 h as a floor, and an expired token is reported as **403**, not 401 ([playlist handler](https://github.com/streamplace/streamplace/blob/dcaae8f5d699ee46880b90ea7ba9ba3cb04289f0/pkg/spxrpc/place_stream_playback_getvideo.go#L531-L549), [Bunny signer test](https://github.com/streamplace/streamplace/blob/dcaae8f5d699ee46880b90ea7ba9ba3cb04289f0/pkg/cdn/bunny/sign_test.go#L11-L14)).
- Live CDN tokens use a separate `--live-cdn-token-ttl` setting with a 5-minute default. Upstream expects a VOD playlist to be fetched once, so playlist refetch is **not** a documented renewal API; Lumen's bounded 403 recovery is a local resilience measure only, and now applies only to HTTPS media URLs carrying `token`/`expires`, not XRPC `403`s for session or policy failures.
- Live media playlists are a sliding in-memory window, re-fetched every few seconds as the viewer-count heartbeat ([lexicon](https://github.com/streamplace/streamplace/blob/dcaae8f5d699ee46880b90ea7ba9ba3cb04289f0/lexicons/place/stream/playback/getLivePlaylist.json#L7-L45), [handler](https://github.com/streamplace/streamplace/blob/dcaae8f5d699ee46880b90ea7ba9ba3cb04289f0/pkg/spxrpc/place_stream_playback_getlive.go#L93-L153)). Upstream's `getPlaybackSession` is authenticated, bound to DID/network address and **never renewed**; a superseded pre-live session returns `PlaybackStartedElsewhere` ([lexicon](https://github.com/streamplace/streamplace/blob/dcaae8f5d699ee46880b90ea7ba9ba3cb04289f0/lexicons/place/stream/playback/getPlaybackSession.json#L7-L21)). Lumen stays anonymous and does not mint owner sessions, so `400`, `401` and `409` are terminal here rather than retry signals. Upstream issue [#1386](https://github.com/streamplace/streamplace/issues/1386) reports slow connections getting trapped in a player remount loop; that is an issue report, not a fixed contract.

Track numbers are stream-specific. Lumen must select renditions by advertised codec, not by a fixed `track` value.

## Supported subset

Lumen implements only:

- HTTPS XRPC playlist and segment/blob reads through Wolfram.
- fragmented MP4 init segments plus `moof`/`mdat` media segments, including explicit `EXT-X-BYTERANGE`.
- H.264 video (Main or High profile, level 4.2 observed) at a conservative resolution selected from the master playlist.
- AAC-LC audio decoded to PCM.

Explicitly unsupported and not advertised: Opus audio, HEVC/VP9/AV1, WHEP/WebRTC, SAMPLE-AES, DRM and generic HLS/MPEG-TS playback. If a stream only offers unsupported renditions, Lumen reports that clearly instead of pretending to play it.

## What exists today

- `src/playback/hls.c`: bounded parser for the verified master/media playlist shapes. It resolves relative HTTPS URLs against the XRPC playlist document URL (root references use the configured origin), extracts `sid`, reads `EXT-X-MAP`, `EXT-X-BYTERANGE`, `EXTINF` and `EXT-X-MEDIA`, selects an AAC rendition by codec prefix, selects only H.264 variants by `CODECS`, and records the `track` for each variant. It also records whether a byte range carried an explicit `@offset`.
- `src/api/client.c`: bounded playlist, binary and explicit `Range` fetches through Wolfram's verified HTTPS transport. Status-aware fetch variants let playback tell an expired-token 403 from a transport failure without logging the signed URL. FFmpeg is never given a URL or protocol.
- `src/playback/player.c`: a single-worker playback engine. It fetches the master playlist, chooses an H.264 variant by width, fetches the media playlist, and feeds init/media bytes through a bounded **non-seekable** AVIO buffer into the `mov` demuxer. Video uses `h264_wiiu`; AAC-LC is decoded to interleaved S16 PCM. Frames are double-buffered and uploaded from the main thread to SDL textures; audio is consumed from a bounded ring through the SDL audio callback. Live playlists are refreshed with the latest `sid`; rotated init segments are refetched and previously fetched segment identities are skipped. Transient live failures use a local capped backoff (1 s, 2 s, 4 s, 8 s; at most 12 retries): transport errors, `404` and `5xx` retry through a fresh playlist fetch, while `400`, `401`, `403` and `409` are terminal. A `403` from an HTTPS signed init or segment URL carrying `token`/`expires` refetches the playlist, finds the same blob under its new signature and resumes from that resource, at most eight times per media source; XRPC `403`s stay terminal. Playlist requests now expose their HTTP status so live retries can reject session/auth failures instead of retrying them.
- Pinned FFmpeg-wiiu static libraries, built by `tools/setup-ffmpeg.sh` with networking, protocols, filters and programs disabled.
- `tests/test_all.c`: host tests for the parser and selection logic using clearly labelled synthetic fixtures.

## Bounds and limitations

- At most 24 MB of buffered fMP4 bytes per pipeline, 2 MB per network fetch, 256 KB of PCM audio, 96 playlist segments and 160 remembered segment identities (the `seg` value, falling back to an HTTPS resource identity without `token`, `expires` or `sid` but with `cid`/`did` preserved). Playlist lines are bounded at 4 KB and stored URLs at 1 KB; longer lines are rejected rather than buffered.
- One video decoder and one AVIO buffer per pipeline. Multiple players are not intended to run at once. The "Video on TV" setting suppresses only the TV video draw; playback, audio and GamePad video continue unchanged.
- No seeking UI. The AVIO layer is non-seekable: consumed bytes are released and the MOV demuxer reads only the fragmented-MP4 stream it is fed.
- Live playlist sliding is best effort: the player refetches with the current `sid`, refetches a rotated `EXT-X-MAP` init segment, skips already-fetched segment identities and retries transient failures with a bounded exponential delay capped at 8 s. Failed live segments are retried through the next playlist fetch instead of the stale URL. `sid` renewal semantics remain unknown; only the documented `seg` value is used as a best-effort identity.
- AAC is accepted only at 48 kHz; other rates continue silently as video-only. Opus is never selected.

No emulator or real Wii U playback verification has been performed. A successful cross-build proves compilation and packaging, not that H.264 decoding, AAC output or SDL surfaces work on hardware.
