# Bobine engineering book

Bobine is an offline desktop media player written in Blood `0.0.30`. The
product specification and acceptance criteria live in [PROJECT.md](../PROJECT.md).
This book covers setup, architecture, and daily commands as the codebase stands
today.

## Toolchain and host setup

Bobine pins Blood `0.0.30` in `package.blood` (`toolchain: "0.0.30"`), separate
from Bobine's own package version (`0.1.0`).

### Linux x86_64 prerequisites

Building and running the desktop window requires:

- Blood `0.0.30` with its matching `std-store`
- Clang 19+ (`23.1.7` on the reference host)
- `wgpu-native` v29 in the host layout expected by `pkg/ui`:
  - `/usr/local/include/webgpu/webgpu.h`
  - `/usr/local/include/webgpu/wgpu.h`
  - `/usr/local/lib/libwgpu_native.so`
- System development packages: `wayland-client`, `xcb`, `xcb-randr`,
  `xkbcommon`, `freetype2`, `harfbuzz`, `fontconfig`, `vulkan`, `alsa`, and
  `dbus-1`.

Do not link system `libavcodec` or `libavutil`. Arch Linux ships GPLv3 builds
under a different major version. Bobine loads a pinned LGPL FFmpeg `8.0.1`
prefix through the explicit-path `dlopen` adapter in
`codec/ffmpeg/codec_ffmpeg.c`; see [third_party/ffmpeg/README.md](../third_party/ffmpeg/README.md)
and decision `0006`.

The Nix package builds offline in the sandbox with `nix build`. It builds the
pinned LGPL FFmpeg `8.0.1` shared libraries, fetches Blood's locked package
cache in a fixed-output derivation, and compiles the default FFmpeg library
path into the binary without adding FFmpeg `NEEDED` entries; see decision
`0007`.

Bobine targets Blood `0.0.30` (`refs/tags/v0.0.30`, commit
`c28f09053cb2fdabfd3bd6ee6aa8222ad3614309`). Linux host limitations that keep
parts of the UI contract from reaching live desktop sessions are tracked in
[docs/linux-host-gaps.md](linux-host-gaps.md).

## Daily workflow

Run from the repository root:

- Update lockfile after changing `package.blood`: `blood pkg lock`
- Fetch locked dependencies: `blood pkg fetch`
- Type-check: `blood check`
- Lint and dead-code audit: `blood lint` and `blood lint --dead`
- Run tests: `BOBINE_FFMPEG_LIB_DIR=<prefix>/lib blood test`
- Build: `blood build` (or `blood build --opt 3 --lto thin` for release and benchmarks)
- Build offline Nix package: `nix build`
- Run locally: `blood run`

## Codebase structure

Bobine is a single Blood package (`bobine`) with `bobine.main` as the entry
point.

### Entry point, CLI, and desktop integration

- `package.blood` / `package.lock`: manifest and pinned Blood `v0.0.30`
  dependencies (`abi`, `audio`, `bsqlite`, `ffv1`, `fuzzy`, `image`, `toml`, `ui`, `ui.app`, `ui.doc`,
  `ui.tokens`) plus the ALSA, FFmpeg, and `mpris_dbus.c` C shims.
- `main.blood` and `cli/{options,parse,decode_check,decode_check_video,pattern_check}.blood`:
  raw-byte argument parsing (`OsPath.from_owned_bytes`, `--` leading-dash
  paths), CLI option validation, mode dispatch (tone, sync-demo, ffv1-demo,
  window-demo, pattern-check, probe-mkv, decode-check, and film playback),
  and bare startup directly into the file browser.
- `packaging/linux/bobine.desktop`: Linux desktop entry with Matroska, WebM, MP4,
  AVI, WAV, FLAC, MP3, Ogg, and Opus MIME types and `NoDisplay=false`.
- `packaging/nix/package.nix`, `flake.nix`, and `flake.lock`: offline Nix
  sandbox build (with `bloodCpu = "generic"` override for pre-2013 CPUs).
- `packaging/aur/PKGBUILD` and `packaging/aur/.SRCINFO`: Arch Linux AUR
  `bobine-bin` binary package installing into `/opt/bobine` with a
  `/usr/bin/bobine` symlink.
- `scripts/build-release.sh` and `scripts/verify-release.sh`: self-contained
  Linux `x86_64` archive builder (`DT_RUNPATH=$ORIGIN/../lib` via `BLOOD_CC`
  wrapper, zero `patchelf`) and clean-install verifier.
- [docs/install.md](install.md), [THIRD-PARTY-NOTICES.md](../THIRD-PARTY-NOTICES.md),
  and [SECURITY.md](../SECURITY.md): installation, licensing/source offer, and
  security policy.

### I/O, containers, and codecs

- `io/media_file.blood`: lossless `OsPath` validation (rejecting URIs and
  non-regular files), resumable file identity, positional reads, and the
  `MediaReader` `File` and `Memory` layers.
- `demux/ebml.blood` and `demux/mkv/{types,reader,headers,index,packets,chapters,codecs}.blood`:
  bounded streaming Matroska/WebM demuxer with graph-checked `SeekHead` scanning,
  `CodecDelay` and discard-padding handling, RFC 9559 lacing, binary-search
  cue seeking, chapter parsing, and extended video/audio codecs (HEVC, VP9, AV1,
  FFV1, Opus, Vorbis, MP3, FLAC, PCM); see decisions `0005`, `0017`, and `0019`.
- `demux/container.blood`, `demux/detect.blood`, and `demux/mp4/{types,ftyp,boxes,sample_entry,tables,search,reader,chapters}.blood`:
  magic-byte format dispatch (`MediaDemuxer`) and a bounded streaming MP4
  demuxer supporting `tkhd` display rotation, `pasp`/`colr`, `ctts`
  presentation-order durations, edit lists (`elst`), multi-audio track
  selection, Nero `chpl` chapters, and direct `mdat` offset reads while
  rejecting encrypted or fragmented streams; see decisions `0008`, `0009`, `0017`, and `0019`.
- `demux/wav/reader.blood`, `demux/flac/{metadata,reader}.blood`,
  `demux/mp3/{headers,reader}.blood`, `demux/ogg/{headers,reader}.blood`, and
  `demux/avi/reader.blood`:
  bounded streaming WAV/RF64, FLAC, MP3, Ogg (Vorbis/Opus), and AVI (MJPEG/PCM)
  demuxers with tag parsing, `SEEKTABLE`/`idx1`/Xing TOC or binary-search
  seeking, and Opus `pre_skip` plus EOS end-trimming; see decisions `0018` and `0019`.
- `codec/{decoder,audio_trim,h264_chroma,fake_decoders,pcm,flac,flac_lpc,ffv1_decoder,ffmpeg}.blood` and
  `codec/ffmpeg/codec_ffmpeg.{c,h}`: decoder error/outcome types, H.264
  AVCC chroma tracking, audio priming/padding trim accounting and video color
  resolution, deterministic
  fake decoders for tests, pure-Blood PCM/FLAC `AudioDecoder` and FFV1
  `VideoDecoder` layers, and the explicit-path LGPL FFmpeg `dlopen` adapter
  supporting H.264, HEVC, VP9, AV1 (`libdav1d`), MJPEG, AAC, MP3, Vorbis, and
  Opus (`libopus`); see decisions `0006`, `0018`, and `0019`.

### Video, audio, resampling, and synchronization

- `fit.blood` and `pattern.blood`: zero-allocation aspect-ratio fit (SAR and
  rotation) and RGBA8 diagnostic test patterns.
- `video/{ffv1,yuv,nv12,rotate}.blood`: FFV1 v3 4:2:0 encode/decode wrappers,
  Q16 scalar reference and AVX2 `u8x16`/`i16x16`/`f32x8`/`i32x8` SIMD
  BT.601/BT.709 YUV420p-to-RGBA8 and NV12-to-RGBA8 converters, and upright
  0/90/180/270-degree RGBA8 rotation; see decisions `0003` and `0021`.
- `audio/{output,alsa,volume}.blood` and `audio/alsa/audio_alsa.{c,h}`:
  `AudioOutput` service, deterministic and real-time-paced fake output layers,
  narrow ALSA C23 shim with `eventfd` wait cancellation, squared-percent volume
  control, and zero-allocation anti-click `GainRamper`; see decision `0001`.
- `resample/{stereo,wsola}.blood`: streaming stereo sample-rate resampler and
  pure-Blood stereo-linked WSOLA time-scaler (`0.25x` to `4.0x`, zero-delay
  `1.0x` bypass, output-capped bounded stepping and incremental EOF flush);
  see decisions `0008` and `0009`.
- `playback/{clock,session}.blood`: audio-master media clock with monotonic
  fallback, pause/seek/speed rebasing, generation epochs, and session state
  machine.
- `sync/{signal,metrics,runner}.blood`: generated 60 fps sync test signal,
  40 ms sync verdict metrics, and live synchronized runner; see decision `0002`.
- `pipeline/{queue,queue_channels,ffv1_demo}.blood`: bounded packet and
  picture queues with byte ceilings, interruptible close, and the FFV1 demo
  pipeline; see decision `0004`.

### Browser, controls, and themes

- `browser/{dir_reader,state}.blood`: raw-byte directory listing behind
  `DirReader.Live` and `DirReader.Memory`, kernel-exact path resolution through
  opened directory descriptors and `/proc/self/fd`, natural ASCII sorting,
  hidden-file filtering, fuzzy filtering, and parent ascent past unreadable
  ancestors.
- `controls/shortcuts.blood`: rebindable shortcut map with Linux physical
  Ctrl/Super translation, conflict policies, capture mode, and reserved
  shell-owned chords.
- `queue/{natural,queue,playlist}.blood`: ordered play queue state with natural
  ASCII sorting, series auto-population, manual override rules, and bounded
  versioned TOML playlist load/save preserving raw path bytes and refusing to
  overwrite media or non-playlist files; see decision `0017`.
- `controls/palette.blood`: fuzzy `CommandPaletteState`, default action
  catalog, and `OverlayStack` Escape dismissal priority
  (`ShortcutCapture -> ConfirmDialog -> ResumePrompt -> Menu -> Palette -> FileBrowser -> QueuePanel -> ChaptersPanel -> HistoryPanel -> DialoguePanel -> Fullscreen`).
- `controls/themes.blood`: flat `ThemeSpec` for Dark (deep black `#050507`/
  `#0C0C0F` with Blood crimson `#E8605B`), Light (`#FFFFFF`/`#F7F7F8` with
  Blood crimson `#C52B30`), and WCAG-AAA High Contrast (`#000000` with
  `#FFD666`/`#FFE600`), wired to `ui.tokens`, `ui.Theme`, `ui.Style`
  hover/pressed/focus states, and `MotionSetting` (with `#D9A653` reserved
  for Suie's star on the empty card); see decision `0013`.

### Profiles, themes and playback state

The CLI resolves the profile directories before the player starts. Empty
or relative XDG variables use the home directory defaults.

| Contents | XDG location | Default |
| --- | --- | --- |
| Appearance, shortcuts and language defaults | `$XDG_CONFIG_HOME/bobine/prefs.toml` | `~/.config/bobine/prefs.toml` |
| Series folders (with `auto_advance`), file languages, subtitle delays, bookmarks, `resume_points`, `history`, and `recent_searches` (SQLite `v2` schema) | `$XDG_DATA_HOME/bobine/bobine.sqlite` | `~/.local/share/bobine/bobine.sqlite` |

`--config-dir DIR` puts both files in one directory. Choose a directory
dedicated to Bobine. On Linux, Bobine sets new and existing profile
directories to `0700` and profile files to `0600`. That includes temporary
TOML files and SQLite journals, WAL and shared-memory files. If Bobine
cannot secure the data directory, it keeps playback changes in memory.
A banner above the controls, the live region and stderr report storage
errors. Check permissions and repair malformed TOML before retrying.

`--private` skips both files, opens an in-memory database before probing the
film and omits the path from reports. A private session can still read an
explicit `--theme-file`.

The storage worker seeds each persistent SQLite connection from the host
through `std.sys.Random`. Private databases and tests use `Random.Fixed`,
so opening the in-memory fallback does not depend on host entropy.

`storage/prefs.blood` reads up to 256 KiB and uses TOML edits and
`write_atomic_os` to preserve comments. Check syntax and unknown keys if
edits fail to save. The player leaves malformed files intact. For example,
a profile can contain the following settings.

```toml
theme = "dark"
theme_file = "my-theme.toml"
motion = "system"
default_audio_lang = "fra"
default_subtitle_lang = "eng"
secondary_subtitle_lang = "jpn"
replay_lead_in_ms = 250
pause_at_cue_end = false

[shortcuts]
toggle_pause = "Alt+P"
subtitle_delay_later = "Alt+X"
```

An explicit shortcut takes precedence over a built-in binding. For example,
`toggle_pause = "S"` keeps S assigned to pause and leaves **Next Subtitle
Track** unbound. Assigning the same key combination twice in the file
is an error.

Run `./bobine --export-theme light > my-theme.toml` to get all supported
colors and metrics. Relative saved theme paths start at the preferences
directory. Explicit CLI paths start at the working directory. The loader
opens a regular file by raw path bytes, checks the 64 KiB bound and validates
contrast. A bad saved theme falls back to the built-in `theme`. A bad
`--theme-file` exits with status 1 before opening the player. Startup flags
override saved settings for one run.

A scoped task in `pipeline/player/storage_worker.blood` owns the database
and writes preferences. The UI sends edits through a bounded channel and
checks for replies without waiting during playback. File opens wait for
earlier edits so a newly selected language takes effect on reopen. Shutdown
drains the queue and joins the worker. On Linux, the browser and player
read the opened directory's path from `/proc/self/fd`. Appending the raw
filename preserves non-UTF-8 bytes and the kernel's interpretation of
symlinks followed by `..`.

Matroska tracks use `LanguageBCP47` when available, then `Language`, then
`und`. The reader bounds each language field to 64 bytes.
`--audio-track` selects the initial track explicitly. Otherwise, Bobine tries
the file's language choice, the nearest marked series folder, then the
global defaults. When the language is unavailable, the default track plays
and the stored choice survives. Switching tracks updates the file and its
nearest marked folder. The palette also offers **Toggle Series Folder** and
**Save Language Preferences**. With no film open, the folder command uses
the browser directory at the instant of activation. The two folder and
language commands and three subtitle delay commands start unbound. Assign
them in Keyboard Shortcuts or the TOML `[shortcuts]` table.

### Subtitles

The probe reads embedded Matroska UTF-8 and ASS/SSA events, one optional
`--sub-file PATH`, then the film stem with `.srt`, `.vtt` and `.ass` in
that order. Discovery preserves raw path bytes and never enumerates the
directory. Opening another film repeats discovery without carrying over
the initial command-line overrides. An explicit file must be a readable,
regular UTF-8 subtitle file. Invalid explicit input exits with status 1.
Malformed neighbors and unsupported streams appear in the report.
Matroska track titles are clipped at a UTF-8 boundary within 128 bytes.
A bad subtitle event or duration disables the affected track. Embedded
cue and span records share the metadata allowance left after opening
the container and reading its seek index.

`--sub-track ID` accepts a key such as `sub:3`, a Matroska track number,
or a one-based list position when no embedded number matches. An unknown
ID fails the open. Without an override, Bobine uses the effective subtitle
languages from the file, the nearest marked folder or global preferences.
Matching text wins over bitmap. With no match, the first external track
can supply the primary unless Off was saved. The secondary must differ
from the primary. Selecting the secondary as primary turns the secondary
off. A subtitle switch preserves the saved file and series audio choices
even during audio fallback. Automatic saves leave the track announcement
in place on success. **Save Language Preferences** records the current
choices, including the language selected with `--sub-track`.

Use `S` or **Next Subtitle Track** to cycle the primary. The **Subtitles...**
menu in Overflow and the command palette offers a role selector, paged
track list, Off, delay controls and size controls. **Cycle Secondary Subtitle**,
**Increase Subtitle Size** and **Decrease Subtitle Size** start unbound.
Their TOML keys are `cycle_secondary_subtitle`, `subtitle_size_up` and
`subtitle_size_down`. The other two keys are `next_subtitle_track` and
`open_subtitles`.

The primary delay changes by 100 ms up to ±10 minutes. A negative delay
moves both boundaries earlier. To adjust the other track, select it as
primary. The database key combines the film identity with `sub:N` for a
Matroska number or `ext:` plus a digest of the external path bytes. The
storage worker restores all offsets at open. Private edits stay in memory.
`subtitle_scale_pct` changes in ten-point steps from 50 to 250.

`subtitles/` parses and indexes immutable cues. The playback clock drives
both tracks and wakes the view at starts and ends, including gaps between
video frames. The scheduler reuses a list of active positions per track.
The view borrows the corresponding cues without copying their text.
`pipeline/player/subtitles_view.blood` wraps and stacks text
between the storage notice and transport bar. It reserves top rows for
secondary dialogue and fits primary top, middle and bottom groups around
them. The picture has a twelve-row ceiling and can shrink text to keep
simultaneous dialogue separate. The overlay has no input handlers or
Tab stops. Bold uses the host face, italics request Noto Sans Italic or
Bold Italic, and underlines are painted under the run. Install suitable
fonts for Japanese glyphs and italic faces. Overrides below 7:1 against
the dark backdrop fall back to white.

The [compatibility notes](../COMPATIBILITY.md#subtitle-coverage) list the
unsupported ASS effects and bitmap limits. See [decision 0014](decisions/0014-storage-toml-themes-and-sqlite.md)
for storage and [decision 0015](decisions/0015-subtitles-parsers-rendering-and-tracks.md)
for parser limits and rendering tradeoffs.

### Dialogue and study state

`playback/study.blood` takes media timestamps from the caller and returns
seek or pause requests. Search matches Unicode text case-insensitively and
keeps the selected track and cue ID when the row still matches. Replay uses
that selection, then the latest active cue, then the last cue that started.
Equal starts follow file order. The default `replay_lead_in_ms` is 250.
With **Pause End** on, replay pauses at the selected line’s adjusted end,
even if the lead-in starts inside another cue.

Cue loops include the lead-in on each pass. Changing the delay recomputes
their bounds from the source timestamps and keeps the remaining play count.
A-B points stay on the media timeline. A manual seek before the start or
at or beyond the end cancels either loop. Closing the panel clears repeat
and automatic pause and restores normal speed, including on film replacement.
If the last frame outlasts a study boundary, the player wakes at that
boundary. A line that overlaps the end of the film counts that pass there.
If the adjusted line starts at or beyond the end, the loop stops even
when its lead-in still fits. Restarting after natural end preserves the
**Pause End** setting and forgets the previous replay target.

Press `S` to pick a primary track and `D` to open Dialogue. Search takes
keyboard input and IME commits. The browser, palette and Dialogue search
fields accept up to 4,096 UTF-8 bytes each. Bobine folds line breaks before
applying `ui.doc.LengthLimit` to the replacement. A paste or IME commit
stops at the last whole grapheme that fits and remains one undo step.
These fields recognize bound Alt shortcuts, including Alt+Space, even in the
same input batch that opens a field. Unbound AltGr characters still type
normally. Opening Dialogue closes the other panels and focuses search.
Even before the first repaint, `Shift+Tab` goes to Close and `Tab` visits
enabled actions and visible rows. `Enter` or `Space` activates the focused
button or row. Without a film, Dialogue stays closed and the visible
panel receives the remaining input.

Keyboard Shortcuts starts with focus on the overlay, even if you press
`Tab` before the first repaint. One `Tab` reaches Reset, two reach Close,
and four reach the first visible Rebind button. `Shift+Tab` reaches the
last visible Rebind button. Assigning a shortcut returns focus to the
overlay. Pressing `Esc` during capture cancels it and focuses Close.
Scrolling keeps focus on Reset or Close, even after reopening the panel.
If scrolling hides the focused Rebind button, focus returns to the
overlay before the next key is handled.

Bobine ignores explicit study shortcut repeats across menu and shortcut
capture focus changes. Keyboard Shortcuts also suppresses repeated panel
openers, even when opened with the mouse. Linux can send printable text without
repeat information, so each text-only press counts, including rapid
cue steps and the first letter of a search such as `day`.

Use `Up`, `Down`, `PageUp`, `PageDown`, `Home` or `End` to move the selection.
After `Tab` focuses a row, navigation starts from that row. The wheel
scrolls without changing the selection. The browser, palette, shortcuts,
Dialogue and both track menus accumulate precise trackpad motion in
24-point steps. A discrete wheel event moves at least one row.
Changing panels, changing directories or navigating a list with the keyboard
clears any partial step. Wheel events after a command in the same input batch
apply to the list that command opens. If scrolling hides the focused subtitle
track, focus moves to the first visible track so `Enter` can select it.

In Dialogue, press `Enter` or click a row to replay. Outside the field, `R`
replays a line. On the canvas, `[` and `]` jump between adjusted cue starts and
`Ctrl+[` and `Ctrl+]` change speed. Saved bindings take precedence.

`pipeline/player/dialogue_view.blood` draws a window of results with
adjusted timestamps, bookmark markers and overlapping secondary text.
`dialogue_wire.blood` routes panel actions, shortcuts and palette commands
through the same player operations. **Loop ×2** counts the initial pass.
**Loop ∞** repeats until cancelled. Choose **A-B** twice to set both
points and a third time to clear them. Set `pause_at_cue_end = true` to
enable **Pause End** when opening Dialogue. Closing the panel leaves the
fullscreen setting alone.

The storage worker loads bookmarks with the film's language choices and
delays. **Bookmark** toggles the selected line or the current position if
no cue is available. **Bookmarks** shows marked cues on the primary track.
When a track has no timings it shows saved positions instead. Selecting
one enables **Replay**. **A-B** works without subtitles. The panel
never runs a storage query during playback. See
[decision 0016](decisions/0016-dialogue-panel-line-replay-and-ab-loop.md).

### Film playback pipeline and UI (`pipeline/player/`)

- **Workers and media core:**
  - `types.blood`, `probe.blood`, `probe_audio.blood`, `probe_slot.blood`, and
    `player_report.blood`: configuration, error/report formatting, decoded-frame
    probing, and off-path replacement film probing with `open_id` superseding.
  - `bridge.blood`, `bridge_queues.blood`, `audio_math.blood`, and
    `speed_transitions.blood`: generation-tagged shared bridge, queue sizing,
    audio clock math, and per-frame speed transition records.
  - `demux_worker.blood`, `video_worker.blood`, `video_decode.blood`, and
    `video_edit.blood`: bounded demuxing with paused-seek audio shedding,
    H.264 decode, hold-frame seek preroll, and edit-list frame clamping.
  - `audio_worker.blood`, `audio_worker_loop.blood`, `audio_loop.blood`,
    `audio_wsola.blood`, `audio_control.blood`, and `audio_poll.blood`: AAC
    decode, bounded source-rate staging, output-capped WSOLA and resampling
    under the 250 ms device PCM cap, replay-ring software pause, and gap hold;
    see decisions `0007`, `0008`, and `0009`.
  - `ui_clock.blood`, `eof_step.blood`, `playback_step.blood`,
    `paused_step.blood`, `pending_actions.blood`, and `player_controls.blood`:
    audio/monotonic clock synchronization, frozen terminal EOF clocks, frame
    stepping, chronological pending action application, and speed/track control.
  - `runner.blood` and `idle_loop.blood`: playback epoch, UI event loop,
    media-free idle startup epoch, and `run_player_alsa` /
    `run_player_fake_headless`; see decision `0011`.
- **Modals, chronological replay, and clipboard:**
  - `ui_state.blood`, `message_handle.blood`, `deferred_ops.blood`, and
    `clipboard_io.blood`: UI state, host message dispatch, unified FIFO
    `PlayerModalOp` queue, and windowed/headless clipboard adapter.
  - `controls_wire.blood`, `controls_shortcuts.blood`, `palette_wire.blood`,
    `browser_ops.blood`, and `browser_provenance.blood`: shortcut, browser,
    palette, and `TextField` input wiring with session-locked actions.
  - `modal_ops.blood`, `modal_commands.blood`, `modal_focus_ring.blood`,
    `modal_replay_ops.blood`, `modal_handoff.blood`, `modal_runner_step.blood`,
    and `overlay_keys.blood`: chronological modal replay, unified handoff
    target and native focus ring, in-loop command execution, and session-keyed
    row identities; see decision `0010`.
- **Views, transport bar, and menus:**
  - `empty_view.blood`: empty-window cinema card with a decorative three-frame
    film strip, Suie's gold star in the last frame, `Open File`, and live
    shortcut hints. Disappears as soon as a film opens; playback frames stay
    free of artwork over a black canvas.
  - `dialog_styles.blood`, `overlays_view.blood`,
    `overlays_shortcuts_view.blood`, `overlays_ghost.blood`, and
    `overlays_layout.blood`: shared dialog typography/keycaps/banners and
    responsive File Browser, Command Palette, and Keyboard Shortcuts dialogs.
  - `transport_state.blood`, `transport_wire.blood`, `transport_input.blood`,
    `transport_view.blood`, and `menus_view.blood`: pure transport visibility
    and formatting state, 3-second pointer-idle auto-hide, `View.on_drag` seek
    scrubber (with coalesced ~30 Hz silent video preview epochs, paused audio
    during drag, and clean commit/cancel restoration) and volume slider, Audio
    Tracks / Playback Speed / Overflow menus, repeat-key suppression, and
    semantic accessibility; see decision `0012`.
  - `queue_view.blood` and `queue_wire.blood`: Resume prompt, confirmation
    dialogs, Queue / Chapters / History modals, chapter stepping, and playlist
    load/save wiring; see decision `0017`.
  - `audio_only_view.blood` shows local artwork, track details and controls
    for audio files. Compact Music Mode in Overflow also switches video
    playback to this layout. At 560 × 300 and above, Up Next shows a
    scrollable window of queue entries. Smaller windows show the next title.
  - `inspector_view.blood` displays the live pipeline snapshot above the
    transport without taking focus. Its details scroll independently.
    `screenshot_dialog_view.blood` keeps the destination and confirmation
    buttons visible while long errors scroll, with a warning in private mode.
    The screenshot notification shows the resolved saved file path without
    taking playback focus. Long paths wrap and scroll below Dismiss. It
    auto-dismisses after 5 seconds (scheduling a single `Shell.at` timer only
    while visible and removing that screenshot timer on dismissal) and clears
    immediately on **Dismiss**, `Esc` before leaving fullscreen, or shutdown. On narrow screens
    the inspector moves below the notification until it closes.

### Tests, fixtures, and CI

- `fixtures/reference-h264-aac.mkv` (`scripts/gen-reference-mkv.sh`),
  `fixtures/{reference-h264-aac,multi-audio-mixed-sr,silent-h264,rotated-90-vfr,tail15dual}.mp4`
  (`scripts/gen-media-fixtures.sh`), and
  `fixtures/{reference-pcm16-stereo,reference-pcm24-mono}.wav` plus
  `fixtures/{reference-16bit-mono,reference-16bit-stereo,reference-24bit-mono,reference-24bit-stereo}.flac`
  (`scripts/gen-lossless-fixtures.sh`), and
  `fixtures/{reference-hevc-aac.mkv,reference-vp9-opus.webm,reference-av1-opus.webm,reference-mjpeg-pcm.avi,reference-ffv1-pcm.mkv,reference-stereo.mp3,reference-stereo.ogg,reference-stereo.opus}`
  (`scripts/gen-format-fixtures.sh`): deterministic CC0 test media.
- `COMPATIBILITY.md`: compatibility ladder, fixture matrix, known gaps, and
  measured verification records (reproduced by `scripts/verify-compat-matrix.sh`).
- `docs/dogfooding-log.md`: two-week daily-driver checklist and issue-log template.
- `*_tests.blood` across all modules: deterministic unit, demux, codec, WSOLA,
  playback, modal replay, transport, `Scene.a11y`, and `ui.Tape` suites.
- `.github/workflows/ci.yml`: Linux x86_64 check, lint, build, pattern check,
  headless tests and playback checks, shellcheck, desktop entry validation, and
  offline `nix build` audit.
- `docs/decisions/`: accepted architecture decision records (`0001`–`0021`).
- `media/image_ops.blood`: bounded cover art decoding/resizing (up to 512 px) and
  non-clobbering PNG screenshot encoding/saving via `pkg/image`.
- `mpris/`: minimal `libdbus-1` `dlopen` adapter (`MprisDbusRaw`), redacted
  snapshot builder (`MprisPrivacy`), and `MprisBackend` service (`Dbus`, `Fake`,
  `Null`) for Linux MPRIS2 media keys and playback status.
- `pipeline/player/extras_wire.blood`, `rgba_pool.blood`, `demux_wake.blood`,
  `inspector.blood`, `inspector_view.blood`, `screenshot_dialog_view.blood`:
  runtime wiring for compact music mode, cover art lifecycle, bounded RGBA8
  buffer recycling with zero-copy displayed-frame swap (budgeted inside the
  256 MiB video memory ceiling), wake-backed paused demux/audio waits, backward
  frame stepping, live pipeline inspector HUD, and MPRIS2 command dispatch.
- `pipeline/player/player_fault_privacy_tests.blood`,
  `player_compat_matrix_tests.blood`, `player_compat_recovery_tests.blood`,
  `player_first_evening_tests.blood`, `rgba_pool_tests.blood`,
  `player_scrub_preview_tests.blood`, `player_scrub_preview_edge_tests.blood`,
  `player_inspector_step_tests.blood`, `screenshot_toast_tests.blood`,
  `player_stress_tests.blood`, `player_stress_suspend_tests.blood`, and
  `player_stress_cycles_tests.blood`:
  fault-injection (`ENOSPC`, partial and interrupted writes with
  `.tmp`/`.blood-tmp-` cleanup checks, deleted queue items, mismatched file
  identity, persistent SQLite write failures), compatibility matrix recovery
  and non-UTF-8 privacy checks, end-to-end "first evening" acceptance flow,
  RGBA8 pool/memory-ceiling and paused wakeup checks, write-audited `--private`
  runs,
  MPRIS2 metadata/redaction/bounds/sync, deferred cover art upload, VFR backward
  frame stepping, PNG screenshot round-trips, saved-toast trigger/expiry/escape
  paths, inspector snapshot tests, suspend/resume monotonic jump, `player_step`
  rebase/telemetry, ALSA `-ENOSYS` re-prepare, and timeout-retry/cancel tests,
  display-scale/extreme-resize layout checks, repeated mid-playback headphone
  unplug/recovery cycles, and 100 full-session open/close plus rapid
  replacement cycles (1,543 total tests passing with FFmpeg enabled).

## Diagnostic commands

Run from the repository root after `blood build`:

- `./bobine --version` / `./bobine -V`: prints `bobine 0.1.0` and exits `0`;
  rejects extra arguments or flags with exit `2`.
- `./bobine --pattern-check`: opens a headless Vulkan window, uploads and
  replaces RGBA8 test patterns, reads back pixels to verify the update, and
  fails nonzero if `wgpu-native` or Vulkan is missing.
- `./bobine --window-demo [--pattern a|b] [--switch-ms N] [--exit-ms N] [--width W] [--height H]`:
  opens a visible test-pattern window with optional timed switch and exit.
- `./bobine --tone [--ms N] [--hz F] [--device NAME]`: plays a 440 Hz stereo
  sine tone through ALSA and prints negotiated format, frames, delay, and
  underruns.
- `./bobine --sync-demo [--width W] [--height H] [--duration-ms N] [--pause-at-ms N] [--pause-ms N] [--device NAME] [--headless]`:
  plays generated 60 fps numbered frames with 1-second flash/tone markers and
  prints sync, CPU, RSS, and underrun telemetry.
- `./bobine --ffv1-demo [--width W] [--height H] [--duration-ms N] [--pause-at-ms N] [--pause-ms N] [--device NAME] [--headless] [--corrupt-once]`:
  exercises FFV1 v3 4:2:0 encode/decode, SIMD YUV420p conversion, stereo
  resampling, bounded queues, and corrupt-packet recovery.
- `./bobine --probe-mkv <path>`: validates raw-byte file opening, Matroska
  headers, tracks, cues, and `seek_to(0)`.
- `./bobine --decode-check <media-file> [--ffmpeg-lib-dir DIR] [--hwdec auto|vaapi|off]`: audits
  the pinned LGPL FFmpeg libraries when needed, decodes all video and audio
  frames to EOF (converting NV12 frames when VA-API is active), defaults to
  `--hwdec off` (opt in with `--hwdec auto|vaapi`), and for video files prints
  `hwdec=vaapi|software` and `pix_fmt=nv12|yuv420p` (pure-Blood
  FFV1/PCM/FLAC/WAV files require no FFmpeg).
- `./bobine [options] [--] [<media-file> ...]`: opens one or more local media
  files (MKV, WebM, MP4, AVI, WAV, FLAC, MP3, Ogg Vorbis, Ogg Opus) into the
  play queue, or launches bare into the file browser. Pure-Blood WAV, FLAC, and
  Matroska FFV1+PCM files do not require `BOBINE_FFMPEG_LIB_DIR`. Supports
  `--playlist PATH` (versioned `.bobine-playlist`), `--no-resume`,
  `--auto-advance`, `--device`, `--ffmpeg-lib-dir`, `--hwdec auto|vaapi|off`
  (defaults to `off`; `auto` and `vaapi` opt into VA-API),
  `--volume`, `--mute`,
  `--theme dark|light|high-contrast`, `--theme-file PATH`, `--config-dir DIR`,
  `--private`, `--reduced-motion`, `--headless`, `--report`, and scripted
  playback/seek/pause/speed/audio-track/second-open flags (`--` terminates
  option parsing so leading-dash filenames work). Invalid CLI options exit 2;
  missing files, invalid/cyclic playlists, or decode failures exit 1.
- `./scripts/build-ffmpeg-lgpl.sh`: downloads, builds, and audits pinned
  LGPL FFmpeg `8.0.1` and verifies vendored headers (`--verify-headers`); pass
  `--help` for usage.
- `./scripts/verify-compat-matrix.sh [--ffmpeg-lib-dir DIR]`: builds a release
  binary into a temporary directory, checks all media fixtures, generates and
  verifies the two-hour FLAC streaming/seek/RSS run, exercises truncated input,
  impossible dimensions, and non-UTF-8 `--private` SQLite integrity, and runs
  the compatibility, first-evening, fault/privacy, lossless, format, and
  subtitle Blood suites.
- `./scripts/bench-bobine.sh [--quick] [--skip-profile] [--ffmpeg-lib-dir DIR]`:
  reproduces the release size, 10,000-cue dialogue search, paired launch/seek,
  60 s paused CPU, sustained 1080p60/4K60, 100 open/close cycle, and
  `blood profile --alloc --heap-live` measurements published in
  [docs/benchmarks.md](benchmarks.md).
- `nix build`: builds `./result/bin/bobine` offline in the Nix sandbox. Check
  with `readelf -d ./result/bin/bobine` (no FFmpeg `NEEDED` entries),
  `nix path-info -r ./result | grep ffmpeg-lgpl`, and
  `env -u BOBINE_FFMPEG_LIB_DIR ./result/bin/bobine --decode-check fixtures/reference-h264-aac.mkv`.

## Accessibility and Linux host gaps

Bobine declares semantic labels, roles, slider range marks and textual values,
radio/switch states, headings, and a polite `transport-live` region verified
without a display via `Scene.a11y`, `FakeShell`, `OutlineText`, and `ui.Tape`.

Blood `0.0.30` still disables the Linux AT-SPI bridge and lacks OS file
drag-and-drop and a hidden pointer cursor. The shell intercepts `Ctrl+Q`,
bare `F11` and `Ctrl+Super+F`. Printable text events lose repeat information.
See [docs/linux-host-gaps.md](linux-host-gaps.md) and decision `0012`.

## Core design constraints

- Keep playback session state, clock math, queue logic, transport visibility,
  and track selection independent of windowing, devices, and filesystem I/O so
  they run under deterministic test layers (`MemFs`, `DirReader.Memory`,
  `AudioOutput.Fake`, headless `ui.app.Runner`, and `ui.Tape`).
- Keep native bindings (`extern service`) behind narrow adapters with explicit
  symbol lists in `package.blood`. Release builds allow Apache-2.0, permissive,
  and dynamically linked LGPL libraries only.
- Enforce explicit bounds on untrusted media, subtitle, attachment, and
  playlist inputs before allocating or passing slices across FFI.
