# Changelog

All notable changes to Lumen are recorded here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/) and the project uses
semantic version tags.

## [Unreleased]

### Added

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

### Changed

- Build now produces `lumen.rpx` and `lumen.wuhb` from pinned Wolfram and FFmpeg-wiiu
  checkouts and refuses a wrong or dirty dependency revision.
- The GamePad playback setting now reports that video is shown on both screens.
