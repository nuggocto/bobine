# Bobine

Bobine is an offline desktop media player written in Blood `0.0.26`. It opens local H.264/AAC Matroska and MP4 files, demuxes and decodes them in-process, and draws its interface with `pkg/ui`. It does not use the network.

Requirements are Blood `0.0.26` with its `std-store`, Clang 19+, `wgpu-native` v29, and the Linux Wayland/X11, Vulkan, text shaping, and ALSA development libraries listed in [docs/book.md](docs/book.md). FFmpeg is loaded dynamically from a pinned LGPL 8.0.1 build; do not link system GPL FFmpeg.

## Build and run

```sh
blood pkg fetch
./scripts/build-ffmpeg-lgpl.sh --prefix "$PWD/build/ffmpeg" --work-dir "$PWD/build/ffmpeg-src"
export BOBINE_FFMPEG_LIB_DIR="$PWD/build/ffmpeg/lib"
blood build
```

`blood build` writes `./bobine`. Run it with no arguments to open the file browser, or pass a film and optional startup flags:

```sh
./bobine
./bobine fixtures/reference-h264-aac.mkv
./bobine --theme light --reduced-motion fixtures/silent-h264.mp4
./bobine --ffmpeg-lib-dir "$PWD/build/ffmpeg/lib" -- fixtures/reference-h264-aac.mp4
```

Themes are flat `dark` (deep black and Blood red), `light` (white and Blood red), and WCAG-AAA `high-contrast`. `--headless` runs the player loop offscreen for tests and diagnostics.

## Playing a film

The bottom transport bar shows play/pause, time, mute and volume, speed, audio track, overflow menu, and fullscreen. While playing, the bar hides after 3 seconds of pointer idle; move the pointer over the video or press `Tab` to bring it back. Drag the scrubber to preview a position and release to seek.

The Audio Tracks, Playback Speed, and overflow menus open above the video. Click outside a menu or press `Esc` to close it. `Esc` closes a menu before leaving fullscreen.

## Keyboard shortcuts

- `Space` or `K`: pause and resume
- `Left`/`Right` or `J`/`L`: seek back and forward 5 seconds
- `Up`/`Down`: change volume
- `M`: mute; `A`: next audio track
- `[` and `]`: lower and raise playback speed
- `.`: step one frame while paused
- `F`: toggle fullscreen
- `Ctrl+O`: file browser; `Ctrl+K` or `Ctrl+P`: command palette
- `Ctrl+,`: keyboard shortcuts editor
- `Ctrl+Shift+T`: cycle theme; `Ctrl+Shift+M`: toggle reduced motion
- `Esc`: dismiss the top overlay, then leave fullscreen
- `Q`: quit

## Documentation

- [docs/book.md](docs/book.md): setup, architecture, and diagnostic commands
- [COMPATIBILITY.md](COMPATIBILITY.md): verified fixtures and test status
- [docs/linux-host-gaps.md](docs/linux-host-gaps.md): Linux host limitations in Blood `0.0.26` and their workarounds
