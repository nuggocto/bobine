# Bobine

Bobine is an offline desktop media player written in Blood `0.0.30`. It opens local Matroska, WebM, MP4, AVI, WAV/RF64, FLAC, MP3, Ogg Vorbis, and Ogg Opus files, decoding WAV, FLAC, and FFV1+PCM in pure Blood without FFmpeg and other codecs (H.264, HEVC, VP9, AV1 via `libdav1d`, MJPEG, AAC, MP3, Vorbis, Opus via `libopus`) through explicit-path LGPL FFmpeg. It draws its interface with `pkg/ui` and does not use the network.

Requirements are Blood `0.0.30` with its `std-store`, Clang 19+, `wgpu-native` v29, and the Linux Wayland/X11, Vulkan, text shaping, and ALSA development libraries listed in [docs/book.md](docs/book.md). FFmpeg is loaded dynamically from a pinned LGPL 8.0.1 build; do not link system GPL FFmpeg.

## Build and run

```sh
blood pkg fetch
./scripts/build-ffmpeg-lgpl.sh --prefix "$PWD/build/ffmpeg" --work-dir "$PWD/build/ffmpeg-src"
export BOBINE_FFMPEG_LIB_DIR="$PWD/build/ffmpeg/lib"
blood build
```

`blood build` writes `./bobine`. Run it with no arguments to open the file browser, or pass a film and optional startup flags:

```sh
./bobine --version
./bobine
./bobine fixtures/reference-h264-aac.mkv
./bobine fixtures/reference-16bit-stereo.flac
./bobine --theme light --reduced-motion fixtures/silent-h264.mp4
./bobine --ffmpeg-lib-dir "$PWD/build/ffmpeg/lib" -- fixtures/reference-h264-aac.mp4
./bobine --hwdec auto fixtures/reference-h264-aac.mkv
./bobine --hwdec off fixtures/reference-h264-aac.mkv
```

Hardware video decoding defaults to `--hwdec off` (software YUV420p) while
per-frame VA-API CPU readback overhead remains unpooled. Pass `--hwdec auto`
to opt in (VA-API → NV12 when a render node and codec are supported, falling
back to software YUV420p automatically) or `--hwdec vaapi` to require VA-API.
Pure-Blood FFV1 ignores `--hwdec`. See
[decision 0021](docs/decisions/0021-vaapi-nv12-and-gpu-import-evaluation.md)
for copy accounting and 1080p60/4K60 measurements.

Themes are flat `dark` (deep black and Blood red), `light` (white and Blood red), and WCAG-AAA `high-contrast`. `--headless` runs the player loop offscreen for tests and diagnostics.

## Make a theme

```sh
./bobine --export-theme dark > my-theme.toml
./bobine --theme-file my-theme.toml fixtures/reference-h264-aac.mkv
```

Edit the exported colors, or keep just a base and the colors you want to change.
For example, this theme gives the dark palette a gold accent.

```toml
name = "Gold"
base = "dark"

[colors]
accent = "#FFD666"
```

Bobine checks contrast and accepts UTF-8 TOML files up to 64 KiB.
To use the theme on every launch, put `theme_file = "my-theme.toml"` in
`prefs.toml` and place the theme beside it. Choosing a built-in theme
clears that setting.

## Preferences and private playback

Bobine saves theme, motion and shortcut edits in
`$XDG_CONFIG_HOME/bobine/prefs.toml` and bookmarks, series, languages and delays in
`$XDG_DATA_HOME/bobine/bobine.sqlite`. The defaults are `~/.config/bobine` and
`~/.local/share/bobine`. Use `--config-dir DIR` to keep both files together.
Use `--private` to ignore the saved profile and discard changes on exit.

Press `Ctrl+K` and choose **Toggle Series Folder** to mark or unmark a film's
folder. **Save Language Preferences** saves the current choices for the film
and its nearest marked folder. Switching audio tracks also saves the language.

## Queues, playlists, chapters, resume, and history

Pass multiple local media files on the command line to start with them queued,
or load a versioned `.bobine-playlist` with `--playlist PATH`. Use
`--auto-advance` to advance on natural EOF and `--no-resume` to skip saved
resume prompts.

Open **Play Queue**, **Chapters**, or **History** from the overflow menu or
`Ctrl+K`. Series folders populate naturally ordered episodes and preview the
next file before enabling auto-advance. Resume prompts verify the file's
device, inode, size, and modification time before offering "Resume at HH:MM:SS"
or "Start over". **Forget This File** and **Clear History** require
confirmation and never delete media on disk; saving a playlist in `--private`
mode also requires an explicit destination and confirmation.

## Subtitles

Press `S` to cycle the primary track through the available tracks and Off.
Open **Subtitles...** from the overflow menu or `Ctrl+K` to choose a second
language, adjust the primary delay by 100 ms, reset it or change the text
size. Bobine remembers the delay separately for each film and track.

```sh
./bobine fixtures/reference-h264-aac.mkv --sub-file fixtures/reference-subtitles.vtt
./bobine fixtures/reference-h264-aac-ass.mkv --sub-track 3 --report
```

Bobine checks for matching `.srt`, `.vtt` and `.ass` names beside the film.
Use one `--sub-file` for another UTF-8 file up to 8 MiB. A bad explicit file
exits with status 1. A bad discovered file produces a warning. Use
`--sub-track` with a track key or number to override the initial selection.
For automatic dual subtitles, set `default_subtitle_lang = "fr"` and
`secondary_subtitle_lang = "ja"` in `prefs.toml`. File and marked series
choices take priority.

Basic ASS styles and line breaks are supported. The menu and report flag
skipped effects such as movement and karaoke. Bitmap PGS and VobSub tracks
are listed without rendering or text search. See the [compatibility notes](COMPATIBILITY.md#subtitle-coverage).

## Replay a line

With the French track active in the ASS example, press `D` and type
`quai`. Press `Enter` to hear the selected line or press `Tab` twice
and `Enter` to play it twice. Each pass starts 250 ms before the line,
or at the start of the film. Use `Up` and `Down` to choose another line.
A second active track adds a translation preview.

**Loop ∞** repeats until you turn it off or seek outside the line.
**Pause End** pauses at the end of a primary cue. **Copy** copies plain
text. **Bookmark** adds or removes a mark and **Bookmarks** filters the
list. With no cue available, **Bookmark** saves the current time.

Choose **A-B** at two different playback positions to repeat the interval.
Choose it again to stop. A-B and time bookmarks work even without subtitle
timings. Closing Dialogue with `Esc` or **Close** clears repeat and automatic
pause, restores 1× speed and keeps fullscreen active.

## Playing a film

The bottom transport bar shows play/pause, time, mute and volume, speed, audio track, overflow menu, and fullscreen. While playing, the bar hides after 3 seconds of pointer idle; move the pointer over the video or press `Tab` to bring it back. Drag the scrubber to preview a position and release to seek.

The Audio Tracks, Subtitles, Playback Speed and overflow menus open above the video. Click outside a menu or press `Esc` to close it. `Esc` closes a menu before leaving fullscreen.

## Music mode, screenshots, inspector, and MPRIS2

Audio-only files open in compact music mode with decoded embedded cover art (up
to 512 px, released on replace and exit), elapsed time, queue, and transport
controls. Use the command palette (`Ctrl+K`) to toggle compact music mode on
video files or open the Pipeline Inspector HUD showing the active demuxer,
decoder (pure Blood vs. LGPL FFmpeg), upload path, rendered/dropped frames,
live A/V offset, underruns, privacy badge, and MPRIS2 status.

Press `.` to step forward and `,` to step backward one frame while paused
(backward stepping pauses active playback and issues a paused seek without
starting audio). Take a PNG screenshot from the command palette; normal mode
saves to a non-clobbering `bobine-<stem>-<HHMMSS>.png` path, while `--private`
mode opens a confirmation dialog pre-filled with `bobine-screenshot-<HHMMSS>.png`
and writes nothing until confirmed. After a save succeeds, a toast displays the
resolved full file path without taking playback focus. It clears after 5 seconds,
on **Dismiss**, or on `Esc` before leaving fullscreen.

Interactive Linux runs expose an MPRIS2 D-Bus interface (`libdbus-1` via
`dlopen`, advertising `CanRaise = false` and `SupportedUriSchemes = []`) for
playback controls, seeking, volume, speed, and track metadata. In `--private`
mode, MPRIS2 publishes a redacted track ID and title and omits paths, artist,
album, artwork URL, and duration.

## Keyboard shortcuts

- `Space` or `K`: pause and resume
- `Left`/`Right` or `J`/`L`: seek back and forward 5 seconds
- `Up`/`Down`: change volume
- `M` toggles mute, `A` cycles audio tracks and `S` cycles primary subtitles
- `D` opens Dialogue with search focused. `R` replays a line outside the search field
- `[` and `]` jump to the previous and next subtitle cue
- `Ctrl+[` and `Ctrl+]` lower and raise playback speed
- `.` / `,`: step forward and backward one frame
- `F`: toggle fullscreen
- `Ctrl+O`: file browser; `Ctrl+K` or `Ctrl+P`: command palette
- `Ctrl+,`: keyboard shortcuts editor
- `Ctrl+Shift+T`: cycle theme; `Ctrl+Shift+M`: toggle reduced motion
- `Esc`: dismiss the top overlay, inspector, or screenshot toast, then leave fullscreen
- `Q`: quit

## Documentation

- [docs/install.md](docs/install.md): installation (`.tar.gz`, AUR `bobine-bin`, Nix flake), `x86-64-v3` CPU note, and LGPL FFmpeg replacement
- [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md): licenses, FFmpeg `8.0.1` corresponding source offer, and runtime libraries
- [SECURITY.md](SECURITY.md): threat model, input bounds, `--private` guarantee, and vulnerability reporting
- [docs/book.md](docs/book.md): setup, architecture, release scripts (`scripts/build-release.sh`, `scripts/verify-release.sh`), AUR packaging (`packaging/aur/`), and diagnostic commands
- [docs/benchmarks.md](docs/benchmarks.md): allocation profile, `@budget` results, and benchmark measurements ([`scripts/bench-bobine.sh`](scripts/bench-bobine.sh))
- [COMPATIBILITY.md](COMPATIBILITY.md): verified fixtures, known gaps, and test status ([`scripts/verify-compat-matrix.sh`](scripts/verify-compat-matrix.sh))
- [docs/dogfooding-log.md](docs/dogfooding-log.md): two-week daily-driver checklist and issue log
- [docs/linux-host-gaps.md](docs/linux-host-gaps.md): Linux host limitations in Blood `0.0.30` and their workarounds
