# Changelog

All notable changes to Lumen are recorded here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/) and the project uses
semantic version tags.

## [Unreleased]

### Added

- The video detail model keeps the record's URI and CID, the author's handle, the view and like counts and the description from `getVideo`. No screen shows them yet (#32). A description too long to keep whole is marked as cut.

### Fixed

- Closing the app no longer replaces a settings file it could not read, because it was damaged, unreadable or from a newer version, with the defaults.
- When the settings file cannot be used, lumen now says so on screen until the file is replaced, and the first setting change keeps it as `lumen-settings.conf.bak` before writing a new one.
- A settings file cut off partway is no longer loaded with some defaults. It needs its `api_base` line, which lumen writes last, ending in a newline.
- Saving settings no longer relies on renaming over the existing file, which the Wii U SD card may refuse. Settings could then be saved only once.
- The app now keeps its rotating seed in `entropy.state`, separate from the packaged `entropy.bin`, so copying `dist/` onto the SD card again no longer replaces it. It refuses to start if the next seed cannot be saved.
- A failed `openssl rand` in `make bundle` no longer leaves a short `entropy.bin` that later runs keep. If an earlier run left one (under 64 bytes), `make bundle` now refuses it and says to delete it. A failed seed step leaves no `lumen.wuhb` in `dist/`.
- When the server's reply leaves a creator's list unable to load more, the title names the creator after the hint, though a long name is clipped.
- A refreshed certificate bundle or other file in `romfs/` is now repacked into `lumen.wuhb`.
- `make bundle` refuses to package without a certificate bundle, and a failed compile or a refusal moves the earlier `dist/wiiu/apps/lumen.wuhb` to `build/`.
- X on Discover now reloads the live streams and videos it shows. It did nothing.
- A creator's video list now offers "Load more", and X on it reloads that creator's videos. It reloaded the main list instead.
- A live stream entry without a creator DID is left out. It showed a card that could not be played.
- One malformed entry in a list of videos, live streams or creators no longer hides the entries after it.
- An empty page of videos that carries a new cursor no longer ends the list with "No more videos"; "Load more" stays available.
- A creator or video whose DID is over 159 bytes can be opened, up to the 261 bytes a supported DID can reach. Paging no longer stops at a long page cursor.
- If the server sends a page cursor too long to use, Lumen now says it cannot load more videos. It ended the list without a word.
- Search results with an unusable handle are listed by DID, or left out if they have neither, instead of showing a blank title and a lone "@". A video with neither a usable URI nor a CID is left out; it could be listed again on every refresh.
- Handles up to the AT Protocol limit of 253 characters are kept whole. Those over 159 were cut, or dropped from the video detail model.
- An identifier too long to keep, such as a DID, URI or page cursor, is now left empty instead of cut. A cut author DID could build a thumbnail address for a different account.
- Server text too long for the API parser's buffers, such as a title, is no longer cut in the middle of a UTF-8 character.
- Video and live lists load again on the Wii U build. The cause was a query encoder in Wolfram that returned out of memory for short inputs; Wolfram now encodes query parameters itself (ewanc26/wolfram#311). The pin moves to that commit.
- `tools/release-check.sh` no longer says CI status was not checked after checking it, and reads `CHANGELOG.md` from the tagged commit, not the working tree.

### Changed

- Thumbnails, video segments and byte ranges now go through their own HTTPS client, separate from Stream.place API calls. The API client now refuses to start if the TLS random source cannot be installed, instead of logging and carrying on.
- Worker threads no longer share the main thread's core or priority. In Cemu the main thread runs on core 1, the core the thumbnail worker was pinned to. Thumbnails now decode on CPU0, API loads stay on CPU2, and playback uses either. Workers start from whichever cores the creating thread is not on, 4 priority steps below it. The playback thread now uses the same helper. The main thread and every worker log their core and priority at startup.
- A thumbnail shown on both the TV and the GamePad is downloaded once and shared between the two image caches, instead of once per screen. At most 4 bodies and 1 MiB are held, and each is released once both screens have taken it.
- Rounded corners are drawn as one rectangle per row and corner instead of one draw call per pixel. The pixels are unchanged; the change cuts the number of SDL calls per card per frame, which reduces heap churn on the Wii U.

### Changed
- Thumbnail fetch and decode run on their own pinned worker, and API loads on another, off the main thread's core. Decoded pixels are uploaded on the main thread. Host builds fall back to SDL threads.
- Thumbnail fetch and decode run on a worker pinned to Wii U CPU1, and API loads on a worker pinned to CPU2, so drawing stays on CPU0. Decoded pixels are uploaded on the main thread. Host builds fall back to SDL threads.
- TV text sizes reduced (title 46, heading 32, body 22, caption 16) so the Discover, Live and Videos screens fit a 1280x720 frame.

### Fixed

- HTTPS requests no longer fail with "TLS verification failed" on builds whose libcurl compiles in a default CA directory. Wolfram is pinned to a revision that clears that directory when the bundled CA file is set; verification stays on.

### Added

- The "Video on TV" setting now toggles TV video output during playback; turning it off leaves audio and GamePad video running.
- Creator cards use the documented anonymous `place.stream.live.getProfileCard`
  endpoint as a thumbnail fallback when the record has no fetchable avatar URL.
- Native WUT/SDL2 foundation with TV and GamePad rendering, input abstraction,
  settings persistence, bounded logging and per-installation entropy setup.
- Anonymous Stream.place API wrapper over Wolfram: health, live streams, videos,
  creator prefix search, video details, playlists and bounded binary fetches.
- Dual-screen Discover, Live, Videos, Creators and Settings screens with
  asynchronous loading and bounded thumbnail caching.
- Host-only parser/playlist tests and a GitHub Actions CI gate.
- Bounded H.264/AAC fMP4 playback: HLS variant and rendition selection, Wolfram-only
  HTTPS fetches, non-seekable AVIO input to the `mov` demuxer, `h264_wiiu` video,
  AAC-to-PCM audio, double-buffered SDL textures and A/V clocking.
- Pinned FFmpeg-wiiu static libraries, built with networking and protocols disabled.
- Documented verification status, supported playback subset and dependency policy.
- SDL-free UI layout helpers shared by rendering and GamePad hit-testing, with host
  tests for row/tab/keyboard geometry, initials and ellipsis-safe text truncation.

### Changed

- Long UI labels are ellipsized with a bounded number of font measurements instead of remeasuring every prefix.
- README now states the bounded live page size and the host-only scope of live retry and signed-CDN renewal behaviour.
- Live Discover now requests and retains 50 streams, matching the documented `getLiveUsers` default and official web client while keeping the list bounded; no live cursor is claimed.
- Relative HLS references now resolve consistently against the playlist document URL, including origin-only bases and query-only references; absolute URLs longer than the 1 KB storage cap are rejected instead of being silently truncated.
- HLS playlists now accept signed URLs up to 1 KB on 4 KB lines instead of rejecting the whole playlist when a token makes a line longer than 1 KB.
- CI push triggers now include `ci/**` and `chore/**` branches.
- CI now checks that the pinned devkitPro image supplies the SDL2, SDL2_image, SDL2_ttf, curl and mbedTLS portlibs before building.
- CI now pins the devkitPro container by verified manifest digest and its actions by commit SHA instead of tracking floating tags.
- The bundled CA file has a documented 180-day refresh cadence, enforced in `make test`; `make cacert` records the refresh date.
- Research notes now describe the actual pinned Wolfram clone setup instead of a planned submodule.
- Test records now mention canonical boolean settings validation in the host-check summary.
- Repository guidelines now point to the implemented `src/api/` and `src/playback/` directories.
- `make bundle` now reports that it created an entropy seed only when it actually does, instead of claiming to refresh an existing seed.
- Research notes now point to the implemented `src/api/` client instead of the obsolete `src/streamplace/` path.
- README now states that `make bundle` preserves an existing entropy seed instead of claiming it refreshes the seed on every run.
- `make setup` now checks out and verifies pinned sources without devkitPro; `make setup-host` is available explicitly, and full Wii U library builds still run when the toolchain is configured.
- Build now produces `lumen.rpx` and `lumen.wuhb` from pinned Wolfram and FFmpeg-wiiu
  checkouts and refuses a wrong or dirty dependency revision.
- The GamePad playback setting now reports that video is shown on both screens.
- The text-size setting now changes both screens immediately instead of after a restart.

### Fixed

- NV12 chroma now advances in two-byte U,V pairs, so columns sharing a chroma sample receive the same colours instead of reading misaligned bytes.
- "Load more" no longer suspends Videos refresh: a fresh first page is merged in with dedupe, keeping the extra pages and paging cursor instead of requiring a restart to see new uploads.
- An expired-token `403` on a signed media URL now triggers a bounded playlist refetch and resumes from the same blob instead of failing playback; dedupe now ignores changing VOD tokens while keeping `cid`/`did` distinctions.
- Live playback now retries transient playlist and segment failures with a capped backoff through the next playlist refresh instead of failing immediately; session/auth failures remain terminal because Lumen does not mint owner playback sessions.
- Signed-URL renewal now applies only to HTTPS CDN media URLs carrying `token`/`expires`; an XRPC `403` for a session or policy failure no longer causes a pointless playlist refetch.
- Thumbnails no longer point at the dead `cdn.stream.place` host: VOD cards use the upstream Bluesky image-CDN pattern with the author DID and blob link, and live cards use the upstream `/api/playback/<user>/stream.jpg` pattern with a two-minute cache-busting bucket. Both URL shapes are source-derived and still unverified on an emulator or console.
- Player status and a bounded elapsed clock now stay visible in the footer once video frames are flowing; finished playback reports a message before returning to the previous tab.
- The creator keyboard now appears on both screens, so a TV-opened keyboard is visible and keeps its own hints instead of hiding generic hints.
- Conflicting navigation buttons now cancel instead of applying two moves in one frame; the on-screen keyboard also turns its page only once when R and Y are both held.
- Profile-card URLs now reject unsafe configured bases with userinfo, query strings or fragments instead of producing malformed avatar URLs.
- Health checks now join `/api/healthz` beneath a configured base URL without duplicating trailing slashes, and reject unsafe bases or paths before sending a request.
- Live segment dedupe now keys on the documented `seg` value, so a refreshed playlist with a new `sid` does not replay already fetched segments; VOD blob URLs keep a token-free resource identity.
- The on-device log is capped at 256 KB with one rotated older copy, so repeated warnings cannot fill the SD card.
- Items with an empty playback key are rejected immediately instead of opening a player that can only fail with a generic playlist error.
- Short or overlong `206` byte-range responses are rejected instead of being passed to the media decoder as a complete fMP4 segment.
- JSON numbers that are non-finite, fractional, negative or larger than a bounded count/duration cap are rejected instead of being cast into impossible viewer counts or durations.
- Thumbnail cropping and scaling are bounded and centred consistently, with invalid image or target sizes rejected before drawing.
- Navigation now keeps the focused row on screen and prevents scroll offsets from running past the end of a short list.
- Text drawn after more than 160 strings in a single frame no longer disappears because the cache could not choose a replacement slot.
- Decoded thumbnails keep their dimensions after Wolfram releases the pixel buffer, so cached images are no longer skipped as zero-sized and drawn blank.
- GamePad creator-keyboard hints are no longer overwritten by the generic hint bar immediately after being drawn.
- Settings files with malformed boolean values are rejected instead of silently treating every non-`1` value as false.
- Repeated thumbnail decode failures now grow the retry backoff; a successful fetch no longer clears the failure count before decoding finishes.
- Full thumbnail caches now reuse the least recently used successful image, so later creator/VOD thumbnails no longer stay blank when every slot is occupied.
- Implicit `EXT-X-BYTERANGE` values are no longer recomputed during download, so a normal segment between ranges cannot redirect the next fetch to the wrong resource.
- TV status messages no longer cover the sidebar hint lines.
- Failed live and video refreshes now use the ten-second retry path instead of waiting a full refresh interval.
- Deleting a creator query down to empty now removes the previous results instead of leaving them on screen.
- Controller instance ID 0 is now tracked and removed correctly when a device disconnects.
- TV sidebar hints no longer sit underneath the global hint bar.
- VOD durations of one hour or longer now show `H:MM:SS` instead of an unbounded minute count.
- Creator entries without a DID are rejected before a request starts, so they cannot load the global video list.
- A second creator tap during an in-flight request no longer relabels the first creator’s videos.
- Creator searches now wait ten seconds after a failure and no longer repeat an unchanged successful query.
- Clearing creator search now removes stale results, and late search responses are ignored when the query has changed.
- Changing the network timeout setting now updates the active API client instead of waiting for a restart.
- SDL_image startup now requires all requested codec flags and releases any partial initialisation immediately.
- Optional JSON fields that are null or wrongly typed no longer produce uninitialized creator handles; parsing keeps the affected field empty.
- Game controllers are opened explicitly at startup and on hotplug, with bounded handle cleanup and held input cleared when a tracked controller is removed.
- Failed thumbnails are retried on a bounded backoff instead of never retrying or being fetched every frame.
- D-pad, keyboard and analog-stick directions are tracked as separate sources, so releasing a stick or key no longer cancels a direction still held elsewhere.
- Focus transitions now clear held and pressed input, so returning from the Wii U Home Menu cannot leave a stuck direction repeat.
- Configured API base URLs with userinfo, queries or fragments are rejected, and the startup log no longer writes the full URL.
- Malformed numeric settings values are rejected instead of being silently coerced to zero.
- Long dynamic list headers, including selected creator handles, are clipped to the screen instead of running over the first card.
- Reopening the creator keyboard now starts at the first character instead of the previous Close button, so the next A press inserts rather than closing it again.
- L/R in the player now moves from the section being watched, so switching sections from Videos reaches Creators instead of Live.
- Thumbnail decoding now uses Wolfram's bounded image API, rejecting oversized sources before any full-size surface is allocated.
- Failed list loads now back off for ten seconds instead of retrying every frame, and Discover continues to the other list instead of being starved by one failing request.
- Empty `streams`, `videos` and `actors` arrays are treated as valid empty results instead of parse errors, so "no matches" and "nothing live" no longer look like connection failures.
- The GamePad list headers no longer sit under the first card; the creator search field and TV creator results now use shared geometry that does not overlap.
- Long card, search and status labels are truncated to the measured width without
  overrunning the text buffer or splitting a UTF-8 character.
- GamePad taps now use the same list, tab, search-field and keyboard geometry that is
  drawn; the keyboard page buttons switch pages and Delete/Next page/Close buttons are
  drawn and reachable by touch and D-pad.
- The creator keyboard shows the current query while it is open, and status messages no
  longer cover its buttons.
- Creator list taps on the GamePad line up with the drawn rows below the search field.
- The player no longer advertises touch controls that are not implemented.
- GamePad touch coordinates are clamped to the DRC screen before hit-testing, so an
  out-of-range SDL finger coordinate cannot select a control.
- Settings Left/Right adjust only value rows; Right now increases values, and action
  rows such as Exit require A.
- Short thumbnail-initials buffers can no longer be overrun by a two-letter label.
- A opens the selected creator when search results are present; Y still opens the keyboard,
  and A opens the keyboard when the result list is empty.
- The keyboard's `[`, `]` and `<` keys now insert those symbols; deletion and page changes
  use B/L/R/Y and the visible action buttons.
- Tapping the left or right half of a Settings value row decreases or increases it; action
  rows still require A.
- A creator-video request that finishes after the user navigated away no longer changes
  the active tab, and B clears stale creator-video context.
- GamePad tab taps now match the drawn tab rows exactly.
- An empty "Load more" page no longer suspends periodic video refresh.
- Thumbnail initials preserve complete UTF-8 codepoints instead of emitting bare lead bytes.
- The loading indicator now appears in the hint bar instead of being hidden beneath it.
- The playback fallback now shows the selected media's title and creator instead of a
  generic heading; a busy creator request reports that another request is running.
- Settings now labels GamePad playback as "Both screens" and Exit as "Press A".
- Leaving playback through Settings or a section switch stops and releases the player
  instead of leaving a paused session behind.

### Security

- Concurrent TLS handshakes now claim unique DRBG counter blocks, so the shared RNG callback cannot reuse randomness across the loader, thumbnail and playback threads.
