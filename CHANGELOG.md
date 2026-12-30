# Changelog

All notable changes to Bobine are recorded here. Release versions follow the
milestones in [PROJECT.md](PROJECT.md).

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
