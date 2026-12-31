# Changelog

All notable changes to Bobine are recorded here.

## `0.0.4` — 2026-12-31

### Added

- Play queues, versioned `.bobine-playlist` loading and saving, MKV/MP4
  chapters, file-identity-verified resume prompts, playback history, and
  confirmation dialogs for forgetting files, clearing history, and saving
  playlists in `--private` mode.
- Streaming pure-Blood WAV/RF64 and FLAC demuxers and decoders for audio-only
  playback without FFmpeg.
- MP3, Ogg Vorbis, Ogg Opus (`pre_skip` and EOS discard padding), AVI
  (MJPEG/PCM), WebM (VP9, AV1 via `libdav1d`, Opus via `libopus`), HEVC, and
  pure-Blood FFV1+PCM support.
- Compact music mode with bounded embedded cover art (up to 512 px), forward
  and backward frame stepping (`.` / `,`), live Pipeline Inspector HUD, and
  Linux MPRIS2 D-Bus controls (`libdbus-1` via `dlopen`) with strict
  `--private` metadata redaction.
- Non-clobbering PNG screenshot capture with a confirmation dialog in
  `--private` mode and a saved-screenshot toast showing the resolved full path,
  auto-dismissing after 5 seconds or immediately on **Dismiss** or `Esc`
  before leaving fullscreen.
- Fault-injection tests for `ENOSPC`, partial/interrupted atomic saves, deleted
  queue items, replaced files, persistent SQLite write failures, and
  write-audited `--private` runs.

### Fixed

- Widened the silent-playback track-switch window in
  `pipeline/player/player_lossless_v4_tests.blood` and set `BLOOD_JOBS=2` in
  `.github/workflows/ci.yml` and `packaging/nix/package.nix` to stop
  oversubscribed CI runners from starving real-time audio/video sync tests.
- Consolidated inspector and screenshot-toast `Escape` dismissal across direct
  and deferred modal paths (`player_dismiss_top_hud`).

## `0.0.3` — 2026-12-30

### Added

- TOML preferences (`prefs.toml`), SQLite storage (`bobine.sqlite`), custom TOML
  themes with contrast checks, series folder language memory, and `--private`
  playback with an in-memory store.
- Pure-Blood SRT, WebVTT, and embedded ASS subtitles with dual rendering,
  per-track saved delays, sidecar discovery, and bitmap PGS/VobSub detection.
- Dialogue search panel (`D`), line replay (`R`), loop-twice, A-B repeat,
  pause-at-cue-end, plain-text copy, and bookmarks.

### Changed

- Upgraded Blood toolchain and locked packages to `0.0.28`, adopting wheel
  input, `LengthLimit`, and `bsqlite` updates.

## `0.0.2` (pre-release) — 2026-12-30

### Added

- Bounded streaming MP4 demuxer (`demux/mp4/`) supporting H.264/AAC, silent
  video, `tkhd` display rotation, variable frame rates, `ctts` presentation
  durations, edit lists (`elst`), and live mixed-sample-rate audio track
  switching while rejecting encrypted and fragmented inputs.
- Pure-Blood stereo-linked WSOLA playback speed control (`0.25x` to `4.0x`)
  with zero-delay `1.0x` bypass, bounded staging, and incremental EOF flush.
- Auto-hiding bottom transport bar (`transport_view.blood`), `View.on_drag`
  seek scrubber and volume slider, and responsive Audio Tracks, Playback Speed,
  and Overflow menus (`menus_view.blood`).
- Bare-startup idle loop (`idle_loop.blood`) opening directly into the in-app
  Blood file browser (`browser/`), plus a Linux desktop entry
  (`packaging/linux/bobine.desktop`, `NoDisplay=false`).
- Fuzzy command palette (`Ctrl+K`/`Ctrl+P`), rebindable keyboard shortcuts
  (`Ctrl+,`), and chronological modal replay with session-locked actions.
- Flat Dark (deep black and Blood red), Light (white and Blood red), and
  WCAG-AAA High Contrast themes (`controls/themes.blood`), reduced-motion
  toggle (`Ctrl+Shift+M`), and an empty-window film-strip card (`empty_view.blood`)
  keeping playback frames free of artwork.
- Headless `Scene.a11y`, `FakeShell`, `OutlineText`, and `ui.Tape` suites,
  plus Linux host gap documentation in [docs/linux-host-gaps.md](docs/linux-host-gaps.md).

### Changed

- Upgraded Blood toolchain and locked packages to `0.0.26`.
- Removed dead definitions (`blood lint --dead` reports zero dead code) and
  consolidated architecture decision records (`docs/decisions/0001`–`0013`) and
  [docs/book.md](docs/book.md).

### Known limitations

- Live Linux screen-reader output (AT-SPI), OS file drag-and-drop, hidden OS
  pointer cursor in fullscreen, and shell-intercepted chords (`Ctrl+Q`, bare
  `F11`, `Ctrl+Super+F`) remain limited by Blood `0.0.26`; see
  [docs/linux-host-gaps.md](docs/linux-host-gaps.md).

## `0.0.1` — 2026-12-28

### Added

- Local raw-byte file I/O (`io/media_file.blood`) and bounded streaming
  Matroska demuxer (`demux/mkv/`).
- Explicit-path `dlopen` LGPL FFmpeg `8.0.1` adapter (`codec/ffmpeg/`) with
  license, major-version, canonical-path, and vendored-header audits.
- Synchronized H.264/AAC film playback pipeline (`pipeline/player/`) with
  SIMD YUV420p-to-RGBA8 conversion, ALSA C23 shim (`audio/alsa/`), bounded
  queues, bidirectional seek, pause/resume, volume/mute, and offline Nix
  sandbox build (`packaging/nix/package.nix`).
