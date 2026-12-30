# Bobine engineering book

Bobine is an offline-first desktop media player written in Blood (`0.0.26`). The
product specification and acceptance criteria live in [PROJECT.md](../PROJECT.md).
This book tracks how the codebase is set up, structured, and operated today.

## Toolchain and host setup

Bobine pins Blood `0.0.26` in `package.blood` (`toolchain: "0.0.26"`), kept
separate from Bobine's own package version (`0.0.1`).

### Linux x86_64 prerequisites

Building and running the desktop window requires:

- Blood `0.0.26` with its matching `std-store`
- Clang 19+ (`23.1.7` on the reference host)
- `wgpu-native` v29 installed in the standard host layout expected by `pkg/ui`:
  - `/usr/local/include/webgpu/webgpu.h`
  - `/usr/local/include/webgpu/wgpu.h`
  - `/usr/local/lib/libwgpu_native.so`
- System development libraries for Wayland/X11, text shaping, Vulkan, and audio:
  `wayland-client`, `xcb`, `xcb-randr`, `xkbcommon`, `freetype2`, `harfbuzz`,
  `fontconfig`, `vulkan`, `alsa`, and `dbus-1`.

Note on codecs: system `libavcodec` on Arch Linux is built with GPLv3 enabled
and a different major version. Do not link it into Bobine. Native decoding
uses the pinned LGPL FFmpeg `8.0.1` build loaded through the explicit-path
`dlopen` adapter in `codec/ffmpeg/codec_ffmpeg.c`; see
`third_party/ffmpeg/README.md` and decision `0006`.

The Nix package builds offline in the sandbox with `nix build`. It builds
pinned LGPL FFmpeg 8.0.1 shared libraries, pins Blood's package cache as a
fixed-output derivation with the git mirror stripped after `blood pkg fetch`,
and compiles the default FFmpeg library directory into the binary while
keeping every FFmpeg library out of `NEEDED` entries; see decision `0007`.

The `pkg/ui` APIs used by Bobine are the Blood `0.0.26` release
(`refs/tags/v0.0.26`, commit `5e39bf1df33b6f948a10ad29dc8060682bf0233d`).
Linux shell limitations that still affect live desktop behavior are listed in
[docs/linux-host-gaps.md](linux-host-gaps.md).

## Daily workflow

Run these from the repository root:

- Lock dependencies after changing `package.blood`: `blood pkg lock`
- Fetch locked dependencies: `blood pkg fetch`
- Run tests: `blood test`
- Type-check: `blood check`
- Lint: `blood lint`
- Build: `blood build` (or `blood build --opt 3 --lto thin` for release and benchmarks)
- Build the Nix package: `nix build`
- Run locally: `blood run`

## Current structure

Bobine is a single Blood package (`bobine`) with `bobine.main` as the entry
point.

- `package.blood` / `package.lock`: package manifest and pinned dependency
  lockfile (`abi`, `audio`, `ffv1`, `fuzzy`, `ui`, `ui.app`, `ui.doc`, and `ui.tokens` from Blood `v0.0.26`, plus the
  ALSA C shim).
- `main.blood` + `cli/{options,parse,decode_check,pattern_check}.blood`:
  `cli/options.blood` defines the parsed `CliOptions` record. `main.blood`
  owns CLI dispatch and the tone, sync-demo, ffv1-demo, and film playback
  (`bobine [--] [<file.mkv|file.mp4>]`) entry points with headless, report, seek,
  pause, volume/mute, second-open, playback-speed, audio-track, theme
  (`--theme dark|light|high-contrast`), and reduced-motion
  (`--reduced-motion`) options. Bare `bobine` with no film path opens the
  player window directly into the file browser; `--window-demo` opens the test
  pattern window. `cli/parse.blood` parses raw-byte arguments,
  positional and `--open-second` paths, `--` leading-dash handling, mode
  selection, option validation, `--ffmpeg-lib-dir`, speed bounds
  (`--speed-milli`, `--speed-at-ms`, `--speed-to-milli`), audio track selection
  (`--audio-track`, `--switch-audio-at-ms`, `--switch-audio-track`), and usage
  errors. Film-only scripted flags such as `--seek-at-ms`, `--audio-track`,
  `--open-second`, `--pause-at-ms`, and `--play-to-end` require a film path.
  Playback paths use raw `OsPath` bytes from `OsPath.from_owned_bytes`.
  `cli/pattern_check.blood` owns the desktop pattern window event loop,
  window-demo, and headless pattern verification. `cli/decode_check.blood` owns
  the `--probe-mkv` and `--decode-check` diagnostics, with `--decode-check`
  accepting MKV or MP4 through `MediaDemuxer` and counting frames overlapping
  the edit start via `cli/decode_check_video.blood` packet-duration tracking.
- `browser/dir_reader.blood`, `browser/state.blood`, and
  `browser/browser_tests.blood`: raw-byte directory listing and file-open
  validation behind the `DirReader` service with `DirReader.Live` and
  `DirReader.Memory` layers, kernel-exact resolution of relative and absolute
  paths and symlink parent traversal through the opened directory descriptor
  and `/proc/self/fd` (with a fallback that joins `/proc/self/cwd` without
  collapsing `..`, or returns the raw path verbatim under descriptor
  exhaustion), natural ASCII
  ordering, hidden-file filtering, fuzzy filtering, truncation limits,
  selection navigation, and parent traversal.
- `controls/{shortcuts,palette,themes}.blood` and their tests: rebindable
  shortcut map with physical Ctrl/Super modifier translation for Linux host
  events, conflict policies (reject, clear-existing, swap), capture mode,
  format labels including printable non-ASCII Unicode scalars, fuzzy
  `CommandPaletteState` with a default action catalog,
  `OverlayStack` Escape dismissal priority, and `ThemeSpec` for Dark, Light,
  and High Contrast themes plus `MotionSetting` system/full/reduced mapping.
- `packaging/linux/bobine.desktop`: Linux desktop entry for Bobine with
  video Matroska and MP4 MIME types and `NoDisplay=false`, so the desktop
  launcher opens the player window (and file browser on bare startup).
- `main_tests.blood`: runs the `ui.app.Runner` lifecycle headlessly through
  `Runner.open_headless`, including image upload, replacement, pixel readback,
  release, quit teardown, sync-demo, ffv1-demo, and playback CLI parsing,
  raw-byte positional and `--open-second` paths, `--` leading-dash handling,
  playback speed and audio track flag parsing, boundary rejection
  (`--speed-milli 249`, `--speed-milli 4001`, incomplete speed/audio pairs),
  invalid playback option and mode-conflict rejection, `--ffmpeg-lib-dir`
  parsing, and missing-file probe, decode-check, and playback errors.
- `codec/decoder.blood`: typed decoder errors and outcomes, configuration and
  frame metadata, and LGPL license and disallowed-path validation.
- `codec/audio_trim.blood`: zero-allocation interleaved stereo trim helper,
  codec-delay and discard-padding trim counters, and video colour resolution.
- `codec/h264_chroma.blood`: H.264 SPS/PPS/slice parsing and AVCC chroma
  tracking.
- `codec/fake_decoders.blood`: deterministic fake `VideoDecoder` and
  `AudioDecoder` layers.
- `codec/ffmpeg.blood`: shareable raw FFmpeg `extern service` bindings with
  public C ABI struct layouts, `probe_ffmpeg_runtime`, and
  `VideoDecoder.Ffmpeg` / `AudioDecoder.Ffmpeg` layers with EAGAIN output
  handling, drain, discard, and frame-size retry. The player and the decoder
  layers share `bobine.codec.FfmpegRaw`.
- `codec/ffmpeg/codec_ffmpeg.c` / `codec/ffmpeg/codec_ffmpeg.h`: explicit-path
  `dlopen` adapter (`RTLD_NOW | RTLD_LOCAL`) with explicit `dlsym` symbol
  resolution, LGPL 2.1 license and major-version auditing, canonical-path checks
  confined to the requested directory, and H.264/AAC decode entry points.
- `codec/trim_color_tests.blood`, `codec/h264_chroma_tests.blood`,
  `codec/fake_decoder_tests.blood`, `codec/ffmpeg_tests.blood`,
  `codec/ffmpeg_chroma_tests.blood`, and `codec/ffmpeg_recovery_tests.blood`:
  pure ABI, license/path, trim, chroma, fake-decoder, and negative `/usr/lib`
  tests that run without FFmpeg; live fixture tests for runtime audit,
  300-frame H.264 decode with flash markers and B-frame drain, chroma tracking,
  480,000-sample trimmed AAC decode with tone bursts, corrupt-packet and seek
  recovery, and truncated-tail EOF handling. Live tests fail when
  `BOBINE_FFMPEG_LIB_DIR` is set and probing fails.
- `fixtures/reference-h264-aac.mkv` and `scripts/gen-reference-mkv.sh`: the
  deterministic CC0 reference Matroska film used by the decoder and
  compatibility checks.
- `fixtures/{reference-h264-aac,multi-audio-mixed-sr,silent-h264,rotated-90-vfr,tail15dual}.mp4`
  and `scripts/gen-media-fixtures.sh`: deterministic CC0 MP4 fixtures for
  H.264/AAC playback and seeking, two AAC tracks at 48 kHz and 44.1 kHz,
  silent video, 90-degree rotated variable-frame-rate video, and a 1.5 s
  picture with a short primary track plus a 6 s alternate track.
- `COMPATIBILITY.md`: the compatibility status ladder, fixture matrix, and
  measured demux, decode, and headless film playback verification records for
  MKV and MP4.
- `io/media_file.blood` / `io/media_file_tests.blood`: lossless `OsPath` local
  path validation with generic `scheme://` and known schemeless URI rejection,
  `open_os` plus `stat_fd` regular-file gate, resumable file identity,
  positional reads, and the `MediaReader` memory and file layers.
- `demux/ebml.blood` / `demux/ebml_tests.blood`: canonical EBML VINT IDs
  (including Matroska `0x80`), sizes, signed lacing VINTs, scalar decoders,
  UTF-8 trimming, and checked timestamp scaling.
- `demux/mkv/types.blood`: demux limits and errors, track, colour, video, and
  audio metadata, cue entries, and demux packets.
- `demux/mkv/reader.blood`: reader constants, EBML element IDs, and the
  bounded pull-based demuxer state and read helpers.
- `demux/mkv/headers.blood`: `EBMLReadVersion` validation, `SeekHead` parsing,
  and info/tracks/cues validation.
- `demux/mkv/index.blood`: segment top-level scan, graph-checked `SeekHead`
  traversal, primary track selection, cue index construction and
  zero-allocation binary search, and `MkvDemuxer` open and accessors.
- `demux/mkv/packets.blood`: block and block-group parsing, `FlagLacing` and
  block-flag validation, `CodecDelay` timestamp shifting, RFC 9559 laced packet
  timing, discard padding placement, `seek_to`, and `next_packet`.
- `demux/mkv/mkv_builders_tests.blood`, `demux/mkv/mkv_open_tests.blood`,
  `demux/mkv/mkv_packets_tests.blood`, and `demux/mkv/mkv_seek_tests.blood`:
  synthetic container encoder fixtures, open and header validation cases,
  packet parsing cases, error cases, and a deterministic mutation sweep.
- `demux/container.blood`: magic-byte container detection (EBML for MKV,
  `ftyp` for MP4), `ContainerFormat`, `ContainerInfo`, and the unified
  `MediaDemuxer` enum that dispatches open, track lists, audio track selection,
  seeking, and packet reads to either demuxer. It also holds the MP4 track
  container parsers: `trak` nesting, `tkhd` (versions 0/1, dimensions, and
  matrix rotation decoding), and `edts`/`elst` edit-list parsing, including
  leading empty and media edit entries and rejection of empty-only edit lists.
- `demux/mp4/`: a bounded streaming ISO BMFF / MP4 demuxer.
  - `types.blood`: box type and brand constants, `Mp4BoxHeader`, sample-table
    run and track data structs (`stts`, `ctts`, `stsc`, `stss`, `stsz`/`stz2`,
    `stco`/`co64`), cursor/candidate/mdat/seek structs, track-build and
    open-scan state, edit-list state, checked timestamp/elst arithmetic, sample
    timestamp/duration/keyframe queries, and `esds`/AudioSpecificConfig
    parsing.
  - `ftyp.blood`: `ftyp` validation, supported major/compatible brand checks,
    and fourcc display-string decoding.
  - `boxes.blood`: top-level and nested box header slicing, `moov`/`mvhd`,
    track kind detection from `hdlr`, `mdia`/`mdhd`/`hdlr`/`minf`/`stbl`
    dispatch, `stsd` entry enumeration, and `avc1`/`avc3`/`mp4a` (plus unknown)
    sample-entry parsing with `avcC` and `esds` extraction. `mvex` inside
    `moov` is detected and rejected as fragmented.
  - `sample_entry.blood`: video sample-entry child boxes `pasp` (display
    aspect ratio normalization) and `colr` (`nclx`/`nclc` colour metadata).
  - `tables.blood`: `stts`, `ctts`, `stss`, `stsc`, `stsz`/`stz2`, and
    `stco`/`co64` sample-table parsers plus track finalization: sample-offset
    resolution, sample-table validation, edit-list media time and leading
    empty offset (`edit_start_ns`), edit end and audio codec-delay/padding
    metadata. Encrypted sample entries (`encv`/`enca`/`sinf`) and any fragmented
    file (`moof` at top level or `mvex` inside `moov`) are rejected, even when
    `moov` carries initial samples.
  - `search.blood`: `stss` membership, binary search for the sample and sync
    sample at or before a target (honouring edit offsets and edit end), and
    checks for later samples before an edit end.
  - `reader.blood`: `Mp4Demuxer` state, top-level `ftyp`/`moov`/`mdat`/`moof`
    scanning, bounded `moov` reads, metadata charging, depth and box-size
    validation helpers, AAC frame duration, public accessors, audio track
    selection, seek planning, `seek_to`, and `next_packet` interleaving and
    payload reads with edit-list bounds and audio discard padding. `mdat` is
    never buffered: packets are read by offset from the `MediaReader`.
  - `mp4_open_tests.blood`, `mp4_packets_tests.blood`, `mp4_seek_tests.blood`,
    and `mp4_helpers_tests.blood`: synthetic MP4 builders, valid and malformed
    open cases, edit lists, VFR timestamps, multi-audio selection,
    unchanged-cursor failed seeks, metadata bombs, and `MediaDemuxer` dispatch
    tests.
- `fit.blood` / `fit_tests.blood`: zero-allocation aspect-ratio fit for
  letterbox, pillarbox, non-square SAR, and rotation.
- `pattern.blood` / `pattern_tests.blood`: zero-allocation RGBA8 quadrant
  pattern generator used by headless pixel checks and visible windows.
- `playback/clock.blood` / `playback/clock_tests.blood`: media clock math,
  audio-master anchoring, pause/resume/seek rebasing, monotonic fallback, and
  frame-step decisions.
- `playback/session.blood` / `playback/session_tests.blood`: playback session
  state machine, generations, open/probe, seek, underrun, silent fallback,
  EOF drain, and close invariants. Opening a replacement while `.Ended` keeps
  the session `.Ended` until the probe succeeds, so a failed replacement still
  allows seeking.
- `sync/signal.blood` / `sync/signal_tests.blood`: generated 60 fps frame
  sequence (sweep bar, one-frame flash each second, frame number) and stereo
  tone bursts on the same media timeline.
- `sync/metrics.blood` / `sync/metrics_tests.blood`: sample summaries, CPU
  percentage, the 40 ms sync verdict, and report formatting.
- `sync/runner.blood` / `sync/runner_tests.blood`: live synchronized
  picture+sound runner with per-generation scoped audio workers, bounded
  command and reply channels, paced frame uploads, controls, telemetry, and
  headless tests. Committed seeks tear down the old worker scope, channels, and
  device handle before spawning a replacement; the replacement opens the device
  first, converts the target at the negotiated sample rate, and the UI rebases
  the clock to that rate before starting audio. Paused seeks open the
  replacement without starting audio. Pause, resume, seek-timeout fallback, and
  timed-out commands anchor the clock at a fresh timestamp after worker join or
  wait. Bridge updates are gated by the playback generation.
- `video/ffv1.blood` / `video/ffv1_tests.blood`: FFV1 v3 4:2:0 stream encoder
  and decoder wrappers, profile size validation, and the planar YUV420p sync
  test frame generator.
- `video/yuv.blood` / `video/yuv_tests.blood`: BT.601/BT.709 YUV420p to RGBA8
  conversion with Q16 scalar reference and `f32x8` SIMD paths.
- `video/rotate.blood` / `video/rotate_tests.blood`: upright RGBA8 pixel
  rotation for 0, 90, 180, and 270 degrees, swapped display dimensions from
  `rotated_dims`, and checked buffer reuse. The player rotates decoded RGBA
  frames before upload and passes the rotated dimensions and rotation into
  `fit_rect`.
- `resample/stereo.blood` / `resample/stereo_tests.blood`: streaming interleaved
  stereo sample-rate resampler with filter-tail flush.
- `resample/wsola.blood` / `resample/wsola_tests.blood`: pure-Blood
  stereo-linked WSOLA time-scaler for 250 to 4000 thousandths of speed, with
  preallocated Hann windows and search buffers, a bit-exact zero-delay bypass
  at 1.0x, pitch preservation at slow and fast rates, in-place rate switching that
  preserves unread input and overlap continuity, exact per-side delay
  transitions at each switch frame, and output-capped bounded processing and
  incremental flushing with pending-work inspection.
- `pipeline/queue.blood`, `pipeline/queue_channels.blood`, and
  `pipeline/queue_tests.blood`: bounded packet, picture, and PCM queues with
  byte caps, blocked-interrupt close, stats, and typed queue-channel helpers
  including non-blocking audio offers that return the packet when full.
- `pipeline/ffv1_demo.blood` / `pipeline/ffv1_demo_tests.blood`: compressed
  FFV1 v3 video plus 44.1 kHz to device-rate resampled stereo audio playback
  with per-generation scoped encode, decode, and audio workers, bounded queues
  under a 256 MiB video-buffer ceiling, corrupt-packet recovery limited to one
  injection across seeks, pre-flight lossless and SIMD checks, paused-seek
  target display, silent video fallback on replacement audio failure, and
  telemetry.
- `pipeline/player/*.blood`: direct H.264/AAC film playback with per-generation
  demux, video decode/convert, and audio decode/resample/write workers,
  generation-tagged packet, picture, and EOF queues, YUV hold-frame seek preroll
  without RGBA conversion, exact audio seek trimming, replay-ring software
  pause, `GainRamper` volume/mute ramps, off-path second-file probing, silent
  fallback on audio loss, scripted pause, seek, volume, second-open, playback
  speed, and audio-track switching options, upright rotated output, MP4 and MKV
  inputs, headless UI tests, and player report and error formatting; see
  decisions `0007`, `0008`, `0009`, `0010`, and `0011`. The implementation is split into:
  - `types.blood`: player constants, FFmpeg status and runtime probe helpers,
    `PlayerError`, `PlayerConfig`, `PlayerReport`, `PlayerFilm`, error messages,
    and report formatting.
  - `probe.blood`: decoded-frame film probe validation.
  - `bridge.blood`: queue sizing, `PlayerShared` mutex bridge, audio EOF
    monotonic timestamping, and paused-seek audio shedding state.
  - `audio_math.blood`: clock and sample conversion math shared by the bridge
    and audio worker.
  - `bridge_queues.blood`: optional-queue sharing, close, release, copy,
    blocking send, and scheduling yield helpers.
  - `video_worker.blood`: video decode state, hold-frame preroll and drain
    handling, and the video decode worker.
  - `video_decode.blood`: FFmpeg video decoder open, send, receive, drain, and
    close operations.
  - `video_edit.blood`: invisible-packet tracking, packet-duration mapping in
    decode order, and edit-range frame timing used by the video worker; a
    frame ending at or before `edit_start_ns` is suppressed, a frame
    overlapping the edit start is clamped into `[edit_start_ns, edit_end_ns)`,
    and a frame whose duration covers a paused seek target releases without
    waiting for the next packet.
  - `audio_worker.blood`: replay ring, audio state, decoder operations, command
    and reply handling, and audio pause/resume.
  - `audio_loop.blood`: audio consume, feed, staged drain, write, and EOF
    handling, including leading edit-start trimming and gap hold. Gap hold
    keeps raw source-rate decoded PCM and releases it through the bounded
    staging budget at the current speed. WSOLA drains retained input and
    leaves tail flushing incremental: the worker calls bounded WSOLA and
    resampler flushes while room remains under the device ceiling, marking
    audio EOF only once both tails and pending PCM are empty.
  - `audio_worker_loop.blood`: the `player_audio_worker` loop, which pumps
    decoded staging and retained WSOLA work before decoding another packet,
    keeps waking for pending WSOLA or incremental EOF flush work, pauses
    packet decoding while staging or the queued PCM ceiling is occupied, and
    applies pending speed changes between drained sub-chunks.
  - `demux_worker.blood`: the `player_demux_worker` loop, early video and
    audio EOF signaling when their container cursors are exhausted, and
    non-blocking audio shedding beyond the 64-packet queue only while a live
    paused seek still needs its target picture. Shed packets set a realign
    flag instead of buffering audio outside the bounded queue, and shedding
    stops as soon as the target is delivered or playback resumes.
  - `eof_step.blood`: audio-EOF and audio-wait reconciliation that records the
    final audio media position and anchors the clock on the latest audio sample
    before switching to monotonic fallback, while video frames or the last
    shown picture still have time left, and transitions to draining only after
    all active streams reach EOF.
  - `ui_state.blood` / `message_handle.blood` / `deferred_ops.blood`:
    `PlayerWinId`, `PlayerMsg`, `PlayerState`, shell declaration, drawing,
    message handling, and the single chronological `PlayerModalOp` queue
    spanning browser, palette, shortcuts navigation, fullscreen exit, and
    activation/dismissal operations, including semantic `PlayerFieldOp` field
    edits carrying their originating key chords and modifiers, delete units,
    clipboard copy/cut/paste, select-all and undo/redo chords, palette and
    browser raw-key fallback ops plus chronological palette/browser tab and
    shift-tab focus handoff ops captured whenever modal work is pending,
    pointer clicks carrying the field's pre-click focus state,
    drag selection with surviving direction anchors, field-selection override
    flags, verbatim native `ui.FieldChange` changes, browser/palette field
    focus flags sharing a per-turn query-blur flag, browser, palette, and
    shortcuts session counters, applied volume percentage, pending
    relative speed/volume/audio-track command accumulation, scripted
    absolute `SeekAt`/`SecondSeekAt` targets clamped to duration with live
    status announcements, and scripted mute/speed updates applied through the
    pending-state helpers so their live announcements stay in sync. Global
    playback shortcuts are not registered while any overlay is open.
  - `clipboard_io.blood`: request/reply clipboard adapter that uses
    `ui.Window.clipboard_read` and `ui.Window.clipboard_write` for windowed
    runs and a deterministic in-memory clipboard when no native clipboard
    surface is available (including headless runs).
  - `controls_wire.blood`: shortcut and overlay command wiring, browser
    query/selection actions with separate scroll offsets for keyboard clamping
    and mouse-wheel browsing, detached-scroll tracking only when wheel input
    actually moves the list so viewport resizes keep selected rows visible
    without overriding intentional wheel scrolling, browser operation and
    wheel-scroll queuing on the single chronological modal queue, dismissal
    records without dropping pending edits or copies, preserves exact
    activation indices and same-batch query typing, leaves live browser query
    text untouched until chronological replay while the field still echoes
    typed input, keeps displayed rows stable while a typed query is pending so
    pointer clicks still hit the painted row, leaves root `Up` navigation and
    its active filter untouched, unconditionally restores search-field focus
    when opening a directory row, queues non-modal root commands behind
    pending modal work so playback, speed, volume, mute, fullscreen, theme,
    motion, and quit compose chronologically, restores focus to newly exposed
    overlays after palette activation, focuses the browser close button when
    shift-tab hands off an outgoing palette, probe request launching
    with `open_id` superseding, modal command-chord registration sharing the
    exact modifier gate with shortcuts handoff while plain keys stay inside
    dialogs, focus
    transitions into newly opened browser, palette, and shortcuts dialogs,
    shortcut capture/reset/close/rebind guarded while capture is active,
    shortcut open/dismiss operations recorded chronologically on the modal
    queue with shortcut opening arming Space-repeat suppression,
    shortcuts navigation queued while modal work is pending and applied
    in chronological order during replay, escape cancelling stray capture,
    escape deferring fullscreen exit while queued modal commands are pending,
    pointer-drag flags left live across replay and cleared on pointer up or
    when the owning session closes, browser row activation stamped with
    the browser session id and queued without eagerly mutating selection,
    eager browser/palette/shortcuts session allocation on every open, browser
    page movement by visible rows, browser close-button focus restoration for
    shift-tab handoffs, and session-id checks that reject stale header, close,
    rebind, reset, and row actions before they can mutate a replacement
    session.
  - `palette_wire.blood`: palette field, movement, activation, close,
    dismiss, and wheel-scroll wiring on the chronological modal queue, queuing
    every `PaletteSelectAndActivate` command as a `PaletteActivateCommand`
    without eagerly closing the palette or pre-opening the destination modal
    so same-batch Close clicks and Escape cancel pending activations uniformly
    across all commands, applying close only immediately when the queue is
    empty, queuing movement and scroll while modal work is pending, detecting
    pending palette activations for raw-key fallback, rejecting stale-session
    activation and close requests, translating palette-to-browser movement
    including page ops for `OpenFileBrowser` and stacked-browser handoff
    including queued wheel deltas, sending raw keys, activation, and
    clipboard/undo chords with exact key chords back to canvas shortcuts,
    preserving field key modifiers when handing trailing palette edits back to
    canvas shortcuts, translating browser deferred ops into palette ops for
    modal retargeting, and sharing field-op-to-canvas key conversion with
    browser canvas handoff.
  - `browser_ops.blood`: browser field, movement, page, parent, hidden,
    activation, selection, and wheel-scroll operations replayed from the
    chronological modal queue with semantic field edits and verbatim native
    field changes, session-guarded parent and hidden operations, pending
    browser activation detection for raw-key and shift-tab capture and
    deferred browser raw-key ops, clipboard
    copy/cut/paste on the replayed active field (preserving text when a host
    clipboard write fails), probing selected files, restoring a visible filter
    and selection for the activated file before a failed probe, preserving the
    current directory, query, and entries when child-directory entry fails, and
    moving `current_dir` to the parent with cleared entries and filter text when
    parent navigation fails so repeated `Up` climbs past unreadable ancestors,
    reconciling scroll after in-place navigation or errors, and cancelling a
    probe when a later dismissal in the same batch supersedes activation.
  - `modal_ops.blood`: the single chronological modal replay loop that drains
    `PlayerModalOp` in FIFO order across browser, palette, shortcuts,
    fullscreen-exit, and deferred root command operations, handles top-level
    lifecycle operations (browser refresh/dismiss, palette/shortcuts open/dismiss)
    before any handoff dispatch and clears stale handoff flags plus focus state
    on every lifecycle transition, closes palette/shortcuts cleanly when a
    browser refresh takes over, restores committed browser and palette queries
    before replay so navigation sees the committed filter, keeps committed vs.
    displayed modal state, synchronizes open flags and overlay visibility at the
    end of replay, applies session ids carried by open operations or allocates
    fresh browser, palette, and shortcuts session ids when absent and rejects
    row activations from stale sessions or directories, suppresses top-overlay
    focus restoration for explicitly blurred queries across opened and reopened
    modals, ignores replacement dismissals while replaying pending activation,
    resets fields on refresh/open, runs the host-shaped field layout and
    clipboard callbacks for clicks, drags, and copies through a fresh probe
    using the painted field's stateless horizontal-scroll formula only when the
    field was focused and zero scroll for blurred-field clicks, executes every
    palette `CommandId` in place at its chronological position with no
    post-loop reordering, guards activation commands on the live palette session
    id, translates trailing palette ops onto a freshly opened or underlying
    browser including transferring pointer-drag ownership during handoff, hands
    trailing palette navigation and wheel ops to shortcuts when a palette
    activation opens the shortcuts panel while dispatching rebound modal
    shortcuts from trailing non-navigation palette ops, replays queued root
    playback commands in place through the shared command executor, closes
    shortcuts/menus chronologically when opening the palette, replays shortcuts
    navigation and wheel deltas on the chronological session, restores
    top-overlay focus only for palette activations or modals reopened after an
    in-batch close when the query was not explicitly blurred, hands trailing
    palette commands to the player canvas when activation exposes it with
    uppercase-letter case fallback while honoring explicit shifted rebinds,
    drives one destination (`PlayerHandoffTarget`) across chained modal opens
    and closes so trailing ops follow browser, palette, shortcuts, or canvas
    without dropping after multi-step handoffs, tracks a handoff focus ring
    across browser, palette, and shortcuts controls plus every focusable
    container (`overlays`, each modal list) to match native Tab/Shift+Tab
    stops, treats containers as non-activating and non-typing while allowing
    command-modifier shortcuts, ignores shifted Space for button activation,
    and feeds chronological raw keys and raw field chords into shortcut
    capture once capture starts mid-replay, forwards trailing browser ops to
    the exposed canvas after file activation with uppercase-letter case
    fallback and modal retargeting, XORs
    repeated mute/fullscreen/pause toggles within a batch, tracks fullscreen
    state through toggles and exits chronologically, dispatches deferred
    fullscreen/quit effects to the runner after the loop, clears pointer drag
    state only when its session ends closed, skips command/probe work cancelled
    by a later dismissal before reopening, and produces an exact focus target id
    when replay explicitly moved focus.
  - `modal_commands.blood`: the shared in-loop command executor and palette
    activation wrapper used by both palette activations and queued root
    commands, including chronological volume steps, fullscreen state tracking,
    command-driven overlay dismissal, overlay opens from commands, respecting
    the live query-blur batch flag instead of clearing it during replay, the
    shared modifier gate for trailing shortcuts-handoff keys, direct capture
    feeding for every queued raw key and raw field chord while capture is
    active, shortcut capture key/text feeding during handoff, refresh and
    overlay close on capture completion, shortcut button activation (capture,
    reset, close), Space-repeat suppression when opening shortcuts during
    replay, and quit cleanup.
  - `modal_focus_ring.blood`: the `PlayerHandoffFocus` state machine and exact
    widget-id mapping for browser, palette, and shortcuts focus rings including
    the focusable `overlays` and list containers in native Blood order, windowed
    row stepping with wrap in both directions, unshifted Space/Enter button
    predicates, and focus target resolution including active shortcut capture.
  - `modal_replay_ops.blood`: browser and palette deferred-op routing through
    the unified handoff target that applies the focus ring, normal query
    editing, button activation, modal-filtered raw-key shortcut dispatch,
    canvas command dispatch, pointer-drag handoff, close retargeting, and
    shortcut capture feeding without duplicating replay logic.
  - `modal_handoff.blood` / `modal_runner_step.blood`: the replay state
    bundle, single `PlayerHandoffTarget` mode shared by every modal stream,
    destination-aware palette and shortcuts close-button ids, modal command
    classification, handoff clearing and close-retarget helpers for
    browser/palette/shortcuts, pre-replay consumption of held Space/Enter key
    repeats while the shortcuts panel is active and modal work is pending, and
    the runner-side modal step that sends
    `FocusNode` for an explicit handoff focus target or falls back to browser
    query restore and top-overlay focus after replay.
  - `overlay_keys.blood`: command, session-keyed palette row, and
    session-keyed browser row key builders shared by the overlay view and
    overlay tests.
  - `browser_provenance.blood`: `ui.TextField` replay through `PlayerFieldOp`,
    applying same-document `NativeChange` changes verbatim,
    `player_field_on_input` routing all query edits, caret and selection moves,
    pointer clicks and drags, and clipboard operations through the deferred
    `PlayerFieldOp` queue while the modal is topmost, capturing field-start
    clicks at byte zero before stale text revisions, extending
    selections through field and window-root pointer drags even beyond field
    bounds, clearing drag state on pointer up or cancel, tracking field
    focus/blur messages so blurred click replay uses zero horizontal scroll,
    locking shortcut-capture focus against backdrop pointer presses, ignoring
    stale selection offsets while applying type, IME commit, and paste changes
    after navigation, preserving directional selection anchors across
    range-edit replay, rebuilding a clean post-navigation field across
    repaints so undo and redo keep only post-navigation edits, remapping the
    caret onto the surviving query, keeping intercepted copy/cut/paste in FIFO
    operation order, forwarding pending palette and browser modified keys
    (including registered modal shortcuts) as raw key ops plus
    pending-browser and pending-palette tab/shift-tab handoff ops whenever
    modal work is pending while excluding plain text, capturing Tab and
    Shift+Tab from root modal containers with pending work, capturing modified
    Escape chords while reserving bare Escape and Tab, and applying the painted
    field's stateless horizontal-scroll formula in the hostless hit fallback
    only for focused clicks. `player_post_nav_clipboard_tests.blood` covers
    repaint-free palette
    and browser field-start clicks plus uninterrupted browser clipboard
    batches, `player_modal_v27_tests.blood` covers stale clicks, modal session
    ordering, scrolled field clicks, capture focus locks, pointer drag
    survival, and repeated toggle XOR, and `player_modal_v28_tests.blood`
    covers browser session isolation, blurred-field zero-scroll clicks,
    backdrop capture locking, palette-to-browser drag transfer, fullscreen
    escape chronology, shortcuts navigation chronology, and relative speed/
    volume/audio-track command composition, and `player_modal_v29_tests.blood`
    covers committed-query hidden toggles, reopened focus restoration versus
    explicit tab focus, session-keyed palette releases, mixed root and palette
    command order, palette-to-shortcuts navigation handoff, saturating volume
    steps, and queued query plus wheel scroll replay, and
    `player_modal_v30_tests.blood` covers blur-aware focus restoration,
    canvas handoff for deferred palette commands, replacement dismissals,
    session-keyed header action releases, and shortcuts page navigation, and
    `player_modal_v31_tests.blood` covers modifier-preserving palette canvas
    handoff, blur-aware browser and palette focus after activation, stale
    shortcuts rebind and reset releases, eager browser session replacement,
    stale header releases across sessions, and direct versus handoff browser
    page movement, `player_modal_v32_tests.blood` covers replay preserving
    query blur, delayed probe failures preserving newer browser focus,
    rebound clipboard/Enter/function/modifier chords during canvas handoff,
    uppercase canvas fallback, and chained shortcuts opens from handoff, and
    `player_modal_v33_tests.blood` covers delayed probe error banners keeping
    the selected row visible or detached scroll preserved, direct palette
    shift-tab handoffs focusing browser close, rebound modal shortcuts during
    shortcuts handoff, and shifted Escape rebinds surviving canvas handoff,
    and `player_modal_v34_tests.blood` covers chronological shift-tab close
    handoffs without repaint or across revealed browsers and palettes, shared
    modifier gating for rebound shortcuts during shortcuts handoff, and
    browser file activation forwarding trailing playback keys to the canvas,
    `player_modal_v35_tests.blood` covers lifecycle ops clearing stale
    handoffs, retargeting trailing ops to exposed surfaces after modal close,
    browser/palette focus-ring stepping and button activation, and shortcut
    focus-ring capture at compact viewport sizes, and
    `player_modal_v36_tests.blood` covers stale-row prevention after pending
    query edits, full Tab/Shift+Tab parity with native focusable containers for
    browser, palette, and shortcuts, registered modal shortcut capture during
    shortcut handoff, chained browser-to-palette-to-canvas handoff, and
    shifted Space leaving modal buttons inactive.
  - `overlays_view.blood`, `overlays_shortcuts_view.blood`,
    `overlays_ghost.blood`, and `overlays_layout.blood`: responsive browser,
    command palette, and keyboard-shortcuts dialogs with a persistent
    `"overlays"` modal barrier carrying the root input handler while any
    overlay is open and zero-sized when idle so it stays out of Tab order,
    modal scrims that stay non-blocking, caller-owned text
    fields, one unconditional `v.on_input` handler per search field that
    routes ordinary edits, caret and selection moves, pointer clicks and
    drags, and clipboard operations through the deferred field-op queue so
    one active field owns text and selection across repaints and modal
    transitions; compact sizing for small and intermediate viewports,
    exact-height fixed rows and fixed-height action buttons that keep selected
    actions inside the list and dialog, inline range titles and single-line
    truncated banners and rows, field-scoped navigation keys, and wheel input
    on the browser, palette, and windowed shortcuts lists. Browser rows are
    keyed by little-endian session id followed by raw directory and filename
    bytes and palette rows by session id paired with command identity so stale
    presses cancel across query and session repaints; browser row activations
    also stamp the current browser session id, shortcuts list rows are keyed by
    session id and row index, and browser, palette, and shortcuts header
    actions sit inside session-keyed rows and stamp the current session id so
    presses cannot survive session replacement. Palette and browser query keys
    forward page navigation through deferred page ops into shortcuts and
    browser handoffs. Only the topmost
    active modal renders interactive controls; a previously committed ghost
    keeps only empty layout containers and an invisible non-editable route
    placeholder during the opening batch so frozen pointer routes cannot emit
    stale button clicks or edit hidden text after a modal switch. Shortcut
    rows highlight the keyboard-selected binding and keep arrow, page, home,
    end, and wheel scrolling clamped on resize while buttons remain reachable
    with Tab and Enter; during key capture the dialog's reset, close, and
    rebind controls render inert, repeat key events are taken without
    dispatching capture input, and pointer presses lock focus back to the
    capture control.
  - `transport_state.blood`: pure deterministic transport bar and menu state,
    pointer-idle hide deadline sync and timers using keyboard-only focus
    modality while active scrub and volume drags stay visible,
    extended-control visibility (`>= 760` pt non-compact), frame-step
    implicit pause state driven by effective playing intent (including Seeking
    and Buffering), drag pointer tracking, time/speed/sample-rate/track label
    formatting and combined position/time labels, scrub ratio/time conversion,
    seekable-duration checks, deterministic menu metrics/panel and bar rects,
    bounded Audio Tracks visible-row calculation and scroll clamping, and
    clamped display position with scrub preview, audio-tail clock advance, and
    paused tail/silent-EOF clock positions.
  - `transport_wire.blood`: transport message handling, effective pending
    play/speed/audio-track/volume helpers with intent-aware Seeking and Ended
    state, modal guards for menu/scrub/reveal actions, unknown-duration scrub
    guards, live status updates with post-turn repaint on live text changes,
    repeat-only suppression of Space/Enter after transport button activation,
    menu selection, palette/browser run, or overlay dismissal,
    volume percent rounding, menu open/close on `OverlayStack`,
    audio menu scroll clamping and wheel routing, chronological relative seek
    step queues, drag-release pointer tracking that clears hover off the bar,
    authoritative scene pointer probing that keeps retained pointer position
    and bar hover synchronized across menu close, pointer dismissal, and
    pointer leave, root focus restoration and repeat suppression when a
    transport menu closes without an overlay, leaked pending step cleanup on
    effective play toggles, focus-visible tracking for auto-hide, and
    continuous pointer-move hide-deadline refresh.
  - `transport_input.blood`: shared transport pointer geometry and input gates:
    pointer-in-rect checks, idle input allowance, idle and overlay pointer
    movement that updates the retained pointer and bar hover only on boundary
    crossings or initialization without revealing a hidden bar behind an
    overlay, overlay leave and menu-dismissal pointer
    replies, repeat-key suppression gates, and menu outside-click/wheel helpers.
  - `transport_view.blood`: bottom transport bar with play/pause, fixed-width
    time box, step, mute and volume slider, speed, audio, overflow, and
    fullscreen controls; primary controls fit from 540 pt wide while secondary
    step and volume controls appear from 760 pt wide; compact layout places the
    9 pt tabular time label in a 98 pt field beside the scrubber in Row 1 and
    leaves the six compact controls alone in Row 2; scrubber, volume, transport
    button, and empty-canvas open handlers consume held Escape/Enter/Space
    repeats; 3-second pointer-idle
    auto-hide while playing with no periodic timer; a visually transparent
    `transport-live` polite live region that stays in the accessibility tree
    while the bar is hidden; `View.on_drag` scrubber with coalesced release seek
    and keyboard seek controls, disabled when duration is unknown or zero with
    unavailable/disabled semantics; explicit textual `View.describe` values on
    the scrubber and volume slider; and compact 320x180 button sizing.
  - `menus_view.blood`: Audio Tracks, Playback Speed, and overflow menus
    integrated with `OverlayStack` `.Menu`, sized from deterministic viewport
    metrics; compact or short-viewport 3x3 speed grids and three-button theme
    rows; viewport-bounded Audio Tracks rows with Prev/page/Next pagination and
    wheel scrolling; effective pending radio selection; radio/switch/heading
    accessibility metadata; and direct Tab/Shift+Tab focus wrapping between
    each menu's first item and `menu-close`, with held wrap-key repeats taken
    so traversal never stops on the `"overlays"` container. Pointer dismissal
    uses the computed panel rect on the root overlay handler rather than
    scrim/panel input containers.
  - `idle_loop.blood`: probe stepping, the shared runner control turn, and the
    media-free idle epoch for empty startup that arms duration/exit timers,
    focuses the browser query on first open, and yields `.Replace` when a
    probed film is ready.
  - `runner.blood`: the playback epoch, event loop, metadata and report
    building, UI runner with empty-startup browser/session initialization, and
    `run_player_alsa` / `run_player_fake_headless`.
  - `pending_actions.blood`: pause/resume/seek/speed/audio-track/mute/volume
    pending-action application inside the player step with live pause/resume
    announcements, pausing a Seeking session into phase-paused with a paused
    target pending so a frame step lands on the seek target instead of playing
    on, clearing stale pending frame steps when a new user seek starts unless a
    paused-step realign is active, Ended replay from 0 ns with intent Play,
    replaced-film live status reset and repaint, chronological
    absolute-plus-step seek composition clamped at every step, advancing the
    pending volume percentage with saturation at 0% and 100% per step before
    applying it, clearing earlier Next Track steps on explicit track selection,
    and advancing audio tracks from the effective selection modulo the track
    list so repeated shortcut/palette commands compose chronologically.
  - `probe_slot.blood`: pending probe request/outcome slot, superseding open-id
    matching, stale-result rejection, interactive probe error surfacing that
    reopens a closed browser with the previous selection visible above the
    error banner while annotating an already-open newer browser session and
    reclamping its scroll for the shorter banner layout, and the token-woken
    probe worker loop.
  - `ui_clock.blood`: audio health observation, clock anchoring and updates,
    live audio-clock refresh before controls (skipped while `.Ended` so the
    terminal position stays frozen), silent fallback, and picture
    upload/presentation.
  - `audio_control.blood`: audio command queueing, startup failure, pause and
    resume commands, gap mode, intent reconciliation, and failure handling.
  - `audio_poll.blood`: `player_poll_audio_pending`.
  - `playback_step.blood`: pending actions, frame deadline scheduling with
    bounded speed-poll wakes, raw-frame gap clock rebasing, `player_playback_step`,
    final-sample drain-end checks that freeze the media clock and session
    position at the terminal picture/audio position, pause and resume across
    draining picture tails, and `player_step`.
  - `paused_step.blood`: paused target completion, including immediate blank
    completion inside a leading video edit, releasing stale displayed frames,
    and resuming a shed-audio paused seek through a clean realign seek.
  - `audio_wsola.blood`: WSOLA scaler lifecycle, source-rate decoded staging,
    output-capped WSOLA/resampler pumping under the 250 ms device PCM ceiling,
    retained-input draining, bounded incremental WSOLA and resampler flush
    steps, stereo-slice processing, and flush helpers for the audio worker.
  - `speed_transitions.blood`: generation-scoped speed transition records,
    pending old-delay lookup for snapshots before a switch frame, and bridge
    transition bookkeeping.
  - `probe_audio.blood`: audio track probing and validation helpers for initial
    and replacement films.
  - `player_controls.blood`: speed preset stepping, audio-track switching,
    pending speed and track application, `MediaClock.set_rate_milli` and
    `MediaClock.rebase_audio` wiring, and frame stepping.
  - `player_report.blood`: film metadata application and `PlayerReport`
    construction and report formatting.
  - `transport_state_tests.blood`, `player_idle_tests.blood`,
    `player_transport_tests.blood`, `player_transport_v1b_tests.blood`,
    `player_transport_v2_tests.blood`, `player_transport_v3_tests.blood`,
    `player_transport_v4_tests.blood`, `player_transport_v5_tests.blood`,
    `player_transport_v6_tests.blood`, `player_transport_v7_tests.blood`,
    `player_transport_v8_tests.blood`, `player_transport_v9_tests.blood`,
    `player_transport_v10_tests.blood`,
    `player_transport_v11_tests.blood`,
    and `player_a11y_tape_tests.blood`:
    deterministic transport label/visibility tests, empty idle timer tests,
    headless `ui.app.Runner` host-event tests for auto-hide, hover, focus,
    pause, scrubber drag coalescing and cancel, keyboard scrubber steps, Audio
    and Speed menus at multiple viewports, overflow themes/motion/commands,
    outside-panel dismissal using computed rects, fullscreen Escape ordering,
    modal guards, effective state labels, volume rounding, compact control fit,
    live multi-audio fixture menu/playback verification, and empty-launch
    browser-to-playback flow; regression coverage for short-viewport speed and
    overflow layout, paginated and wheel-scrolled 13-track audio menus,
    unknown/zero-duration scrub guards, Seeking/Ended play state, video-EOF
    timeline advance, batched seek and track chronology, delivered slider values
    and range marks, inert Tab containers, ended transport repaint and live
    status, Space/Enter menu activation repeat suppression, empty-canvas modal
    guards, fixed-width controls during volume drag, hidden-bar and menu-close
    pointer hover tracking, resize focus/drag cleanup, paused audio-tail clock
    position, chronological relative seek folding, resolved seek/audio track
    announcements, empty-session report output, and three-tier menu sizing at
    threshold viewports, drag-off-bar and modal-close hover cleanup, rendered
    control width versus measured text width from 540 to 960 pt, replaced-film
    ended announcement reset, step-frame pause announcements, held activation
    key suppression after modal close, pointer menu dismissal with held
    activation keys, repeat suppression on focused transport targets and
    search-field openers, repeat suppression after resize removes a focused
    extended control, hidden-bar Tab/Shift+Tab reveal retaining Play focus after
    menu and modal dismissal, menu focus across resize,
    audio wheel scroll and panel-padding clicks, held Escape after cancelling
    shortcut capture (including batched capture cancellation keeping Close
    focused), scene-pointer hover across menu selection and leave,
    same-batch pause/step leak cleanup, paused-step realign preservation through
    pause/resume, held transport activation repeats after video clicks, same-batch
    palette/browser action repeat suppression, stacked modal close focus retarget
    repeat suppression, volume drag visibility under auto-hide, hidden-bar overlay
    pointer gating, padding-inclusive threshold layout, and
    padding-inclusive extended transport row layout, held-capture and pending
    shortcuts Space/Enter repeat suppression, scripted absolute seek clamping
    and composition, scripted mute/speed live announcements, transport-menu
    Tab/Shift+Tab wrapping between the first item and close, plus `Scene.a11y`
    range/live/radio/switch/heading audits, `ui.Tape` keyboard navigation, and
    Dark/Light/High Contrast plus reduced-motion rendering with `OutlineText` at
    both viewport sizes.
  - `player_unit_tests.blood`, `player_live_tests.blood`,
    `player_audio_tests.blood`, `player_edge_tests.blood`,
    `player_probe_tests.blood`, `player_mp4_tests.blood`,
    `player_edit_tests.blood`, `player_speed_tests.blood`,
    `player_eof_tests.blood`, `player_vfr_tests.blood`, and
    `player_vfr_edge_tests.blood`: shared test
    helpers, formatting and capacity checks, live playback and seeking, audio
    pause/resume/gap/sample-rate behavior, constrained-pool and timeout cases,
    corrupt extradata and audio-budget probing, video-tail cases, live MP4
    playback, multi-audio switching, silent video, rotated VFR video, leading
    empty edit-list video/audio suppression, paused blank targets and frame
    release, raw gap-hold speed scaling and clock rebasing, steady/transition
    WSOLA speed marker accuracy, paused-stepping regression coverage,
    audio-EOF reconciliation before pause or speed controls, paused seek
    realignment and audio shedding, first-picture seek sync anchoring, edit
    overlap clamping, early audio EOF under video backpressure, live clock
    refresh before controls, quarter-speed queued PCM ceilings, track switches
    and relative seeks after a frozen EOF position, and VFR long-frame,
    delayed-speed, audio-tail, final-sample duration, and bounded
    speed-transition EOF regressions.
- `audio/output.blood` / `audio/output_tests.blood`: audio output service
  contract, tone generation, fake output layer (deterministic by default with
  opt-in real-time pacing, a bounded queue, and interruptible waits), and
  tests.
- `audio/alsa.blood` / `audio/alsa/audio_alsa.c` / `audio/alsa/audio_alsa.h`:
  ALSA C shim, `AudioOutput.Alsa` layer, and `run_alsa_tone`.
- `audio/volume.blood` / `audio/volume_tests.blood`: squared-percent volume
  control, mute-preserving volume steps, and anti-click `GainRamper` with
  zero-allocation interleaved stereo application and partial-write rollback.
- `docs/decisions/`: numbered architecture decision records
  (`NNNN-short-title.md`).
- `third_party/ffmpeg/README.md`, `third_party/ffmpeg/include/`,
  `third_party/ffmpeg/COPYING.LGPLv2.1`, and `scripts/build-ffmpeg-lgpl.sh`:
  pinned LGPL FFmpeg 8.0.1 source details, the 29 vendored unmodified headers,
  the LGPL-2.1 text, and the build/audit/header-verification script.
- `flake.nix` / `packaging/nix/package.nix`: Nix flake and offline sandbox
  package with pinned LGPL FFmpeg 8.0.1 shared libraries, a fixed-output
  Blood package cache derivation with the git mirror stripped, staged Clang
  headers, and Mesa lavapipe Vulkan ICD wiring.
- `.github/workflows/ci.yml`: Linux tests, lint, build, FFmpeg prefix cache and
  audit with vendored-header verification, Vulkan pattern-render check,
  `--probe-mkv` and `--decode-check` checks for MKV and MP4, non-UTF-8
  `--decode-check` path check, negative `/usr/lib` rejection, LGPL library-swap
  check, headless MKV playback checks for natural EOF, a paused seek, and a
  non-UTF-8 path, quick headless MP4 checks for 1.5x speed, multi-audio track
  switching, silent natural EOF, and rotated VFR natural EOF, shellcheck of
  `scripts/build-ffmpeg-lgpl.sh`, `scripts/gen-reference-mkv.sh`, and
  `scripts/gen-media-fixtures.sh`, and full Nix `nix build` verification of
  `NEEDED` entries, FFmpeg store closure, and environment-free `--decode-check`
  for both MKV and MP4.

## Diagnostic commands

Run from the repository root after `blood build`:

- `./bobine --pattern-check` opens a headless Vulkan window with
  `Runner.open_headless`, verifies `CAP_UI_SCALE` and a non-empty pixel size,
  uploads Pattern A, reads back BGRA8 pixels, replaces it with Pattern B,
  confirms the pixels changed and match, releases the image, and exits. It
  fails nonzero when `wgpu-native` or Vulkan is missing.
- `./bobine --window-demo [--pattern a|b] [--switch-ms N] [--exit-ms N] [--width W] [--height H]`
  opens a visible window, optionally switches the pattern and exits through
  `Shell.at` deadlines, and prints the final pattern and window size.
- `./bobine --tone [--ms N] [--hz F] [--device NAME]` plays a sine tone
  through ALSA (`default` device, 440 Hz, 1000 ms by default), prints the
  negotiated format, sample rate, channels, buffer and period frames, pause
  support, frame counts, maximum delay, and underruns, and exits 1 with the
  reason when the device cannot open.
- `./bobine --sync-demo [--width W] [--height H] [--duration-ms N] [--pause-at-ms N] [--pause-ms N] [--device NAME] [--headless]`
  opens a window and plays generated 60 fps numbered frames at 320×180 by
  default, flashing a frame and playing a 50 ms tone once per second. Audio
  progress drives the media clock; `Space` pauses/resumes, `Left`/`Right` seek
  by one second, `F` toggles fullscreen, and `Esc` leaves fullscreen before
  closing. `Q` closes cleanly. `--duration-ms` makes the run self-terminating;
  `--pause-at-ms` and `--pause-ms` script a pause and auto-resume. The report
  includes frame, drop, flash, underrun, render, upload, input-latency,
  internal A/V offset, CPU and RSS figures. Internal A/V offsets come from the
  runner's own media/upload timestamps only; external sync checks need a
  separate hardware recording that compares recorded flash and tone onsets on
  a common clock. The report prints a sync verdict of `within 40 ms`,
  `over 40 ms`, or `unmeasured`, plus `audio_interrupted` and
  `silent_fallback` flags. The verdict is `unmeasured` unless frames rendered,
  real device-consumed audio frames, and valid live A/V offset samples are all
  present; silent fallback intervals are excluded from A/V offsets, and a
  sustained mid-run audio stall or any observed underrun (including during
  pause) marks playback interrupted and invalidates the verdict. Device loss
  or a failed audio command stops the worker and continues on the monotonic
  clock. `--headless` uses an offscreen window and the in-memory fake audio
  layer with opt-in real-time pacing for CI and tests. The visible path uses
  real ALSA.
  Blood `0.0.26` lacks a usable `Thread.spawn` path for this worker, so the
  audio thread runs in a scoped `std.tasks.PoolTasks` fork over non-blocking
  ALSA writes, bounded command/reply channels, and short `Channel.recv_timeout`
  pacing waits instead of blocking native poll on pool tasks, including bounded
  suspend-recovery retries. The worker enforces a 250 ms PCM queue cap and
  verifies the played position and underruns before each write; the UI thread
  joins the worker before releasing channels or shared state, and seek-timeout
  fallback finalizes after that join.
- `./bobine --probe-mkv <path>` opens one local regular file from raw
  `OsPath` bytes, including leading-dash names and non-UTF-8 bytes, prints the
  display-safe path, length, identity, duration, track summary, cue count, and
  the first packet's track, timestamp, and byte count, and exercises
  `seek_to(0)` when cues exist. Missing paths, non-regular files, and malformed
  containers print a typed diagnostic to stderr and exit 1.
- `./bobine --decode-check <file.mkv|file.mp4> [--ffmpeg-lib-dir DIR]` probes the FFmpeg
  runtime (using the optional explicit library directory, otherwise
  `BOBINE_FFMPEG_LIB_DIR` and the normal executable-relative search), opens the
  file through `MediaFile`, `MediaReader.File`, and `MediaDemuxer` (MKV or
  MP4), and decodes every H.264 video frame and AAC audio frame through the FFmpeg layers,
  retrying `NeedOutput` sends before draining both decoders to `.Eof`. It
  checks that video PTS values are strictly increasing and that video frames,
  audio frames, and a consistent audio sample rate are present when the file
  has an audio track. On success it prints one line with the path, avcodec and
  avutil versions, canonical library paths, avcodec license, video frame count,
  audio frame count, and sample rate. Invalid or rejected libraries (including
  `/usr/lib`), missing paths, demux errors, and decoder errors print a typed
  diagnostic to stderr and exit 1.
- `./bobine [--] [<file.mkv|file.mp4>] [--device NAME] [--ffmpeg-lib-dir DIR] [--volume N] [--mute] [--headless] [--play-to-end] [--duration-ms N] [--exit-at-ms N] [--pause-at-ms N] [--pause-ms N] [--seek-at-ms N] [--seek-to-ms N | --seek-delta-ms S] [--open-second PATH] [--open-second-at-ms N] [--speed-milli N] [--speed-at-ms N --speed-to-milli N] [--audio-track ID] [--switch-audio-at-ms N --switch-audio-track ID] [--theme dark|light|high-contrast] [--reduced-motion] [--report]`
  opens a single local H.264/AAC Matroska or MP4 film and plays it through the
  UI event loop with the demux, video, and audio workers. Without a film path,
  bare `bobine` opens the player window directly into the Blood file browser
  with no media threads. Dismissing that browser reveals the empty-canvas
  `Open File...` button and leaves no playback or hide timers armed.
  `--window-demo` remains the test pattern window. While playing, the bottom
  transport bar auto-hides after 3 seconds of pointer idle; moving the pointer
  over the video or pressing `Tab` reveals it. The scrubber supports pointer
  drag preview with one seek on release plus Left/Right/Shift+Left/Shift+Right/Home/End
  keyboard control. The Audio Tracks, Playback Speed, and overflow menus open
  above the video, close on outside click or `Esc`, and show radio/switch
  semantics; `Esc` closes a menu before exiting fullscreen. Options map directly
  onto `PlayerConfig`; film-only scripted flags require a film path, the `--`
  marker lets filenames start with `-`, and
  positional and `--open-second` paths keep raw OS bytes so non-UTF-8 names
  work. `--volume` accepts 0 to 100, `--seek-to-ms` and `--seek-delta-ms`
  require a positive `--seek-at-ms` and are mutually exclusive, and
  `--ffmpeg-lib-dir` must be non-empty. `--speed-milli` sets the initial speed
  from 250 to 4000 thousandths (default 1000); `--speed-at-ms` and
  `--speed-to-milli` script a speed change and must be used together.
  `--audio-track` selects an initial audio track number;
  `--switch-audio-at-ms` and `--switch-audio-track` script an audio track
  switch and must be used together. `--theme` selects the initial Dark, Light,
  or High Contrast theme, and `--reduced-motion` starts with reduced motion.
  `--headless` uses an offscreen window and the real-time-paced fake audio
  layer; the visible path uses ALSA. `--report` prints the player report in the
  headless path, which runs automatically for `--headless`. `Space`/`K` pauses
  and resumes, `Left`/`Right`/`J`/`L` seek back and forward 5 seconds,
  `Up`/`Down` change volume, `M` toggles mute, `A` cycles the audio track,
  `[`/`]` lower and raise playback speed, `.` steps one frame while paused,
  `F` toggles fullscreen, `Ctrl+O` opens the file browser, `Ctrl+K`/`Ctrl+P`
  opens the command palette, the mouse wheel scrolls the browser, palette, and
  shortcuts lists, `Ctrl+,` opens keyboard shortcuts where arrows, PageUp,
  PageDown, Home, and End navigate all bindings,
  `Ctrl+Shift+T` cycles the theme, `Ctrl+Shift+M` toggles reduced motion, and
  `Q` quits. `Esc` dismisses the topmost overlay in priority order
  `ShortcutCapture -> Menu -> Palette -> FileBrowser`, leaves fullscreen next,
  and never quits playback. Toolbar, scrubber, menus, and accessibility design
  details are recorded in decision `0024`; deterministic transport state and
  empty startup are in decision `0023`. Queue, report, and playback details
  live in `pipeline/player/` and decisions `0007` and `0008`. Invalid options,
  duplicate paths, and mode conflicts print an actionable diagnostic to stderr
  and exit 2. Missing files and decode errors print an actionable diagnostic to
  stderr and exit 1.
- `./bobine --ffv1-demo [--width W] [--height H] [--duration-ms N] [--pause-at-ms N] [--pause-ms N] [--device NAME] [--headless] [--corrupt-once]`
  plays generated 60 fps frames through FFV1 v3 4:2:0 encode and decode,
  `f32x8` SIMD YUV420p-to-RGBA8 conversion, and `Window.upload_image` /
  `Window.replace_image`. `--width` and `--height` default to 320×180 and must
  be 16 to 4096, divisible by 4. Audio starts at 44.1 kHz, resamples into the
  negotiated device rate, and writes non-blocking PCM under a 250 ms queue cap
  with `Channel.recv_timeout` pacing. Software pause retains unplayed resampled
  frames in a bounded circular replay ring instead of resetting the resampler,
  so resume stays bit-exact across fractional boundaries. A pre-flight check
  verifies byte-exact FFV1 frame 0 losslessness and reports the maximum SIMD
  versus scalar channel difference. `--corrupt-once` flips one payload byte on
  frame 2 once per run to verify checksum rejection and decoder reset.
  `--pause-at-ms` and `--pause-ms` script pause and resume; while paused, the
  encode worker sleeps in 10 ms slices after producing the initial frame so it
  does not keep filling the packet queue. Short pauses still include in-flight
  worker settle time, while the 1% idle CPU target is measured over a
  60-second average. `Space` pauses and resumes, `Left`/`Right` seek by
  replacing all three workers and queues (polling teardown and audio command
  replies through `Shell.at` so UI events stay responsive), `F` toggles
  fullscreen, `Esc` leaves fullscreen before closing, and `Q` closes cleanly.
  A paused seek presents the target frame without starting audio; a failed
  replacement audio open or start joins old workers first and switches to a
  silent video epoch on the monotonic clock. Picture queue capacity scales with
  frame size so worker YUV and RGBA buffers plus queued pictures stay within
  256 MiB. The report
  prints frame counts, rejected corrupt packets, lossless and SIMD checks,
  resampler rates and totals, decode/convert/upload timings, audio underruns,
  internal A/V offsets (kept separate from external hardware capture), CPU,
  RSS, and the 40 ms sync verdict. `--headless` uses an offscreen window and
  real-time-paced fake audio; the visible path uses ALSA.
- `./scripts/build-ffmpeg-lgpl.sh --help` lists the FFmpeg download, build,
  audit, and `--verify-headers DIR` options documented in
  `third_party/ffmpeg/README.md`. `--verify-headers` fails on a missing or
  byte-different vendored header in the installed prefix include directory.
- `nix build` builds `packaging/nix/package.nix` offline in the Nix sandbox,
  including pinned LGPL FFmpeg 8.0.1 and the fixed-output Blood package cache,
  and produces `./result/bin/bobine`. Verify the result with
  `readelf -d ./result/bin/bobine` (contains `libwgpu_native.so` and no FFmpeg
  `NEEDED` entries), `nix path-info -r ./result | grep ffmpeg-lgpl` (the
  runtime store closure includes the pinned LGPL FFmpeg), and
  `env -u BOBINE_FFMPEG_LIB_DIR ./result/bin/bobine --decode-check fixtures/reference-h264-aac.mkv`.

## Accessibility and Linux host gaps

The player exposes semantic labels and roles for playback controls, seek and
volume slider ranges, menu radio and switch states, headings, and a polite
live region for transport status updates. These nodes are verified without a
display through `ui.Scene.a11y`, `ui.FakeShell`, `ui.OutlineText`, and `ui.Tape`
in `pipeline/player/player_a11y_tape_tests.blood`.

Blood `0.0.26` still has four Linux host gaps: its AT-SPI screen-reader bridge
is disabled, OS file drag-and-drop is not wired, `PointerCursor` has no hidden
variant, and the shell consumes Ctrl+Q, bare F11, and Ctrl+Super+F before app
key dispatch. Each gap, its effect in Bobine, Bobine's current workaround, and
a minimal upstream note are in
[docs/linux-host-gaps.md](linux-host-gaps.md). See decisions `0023` and `0024`
for transport state/startup and bar/scrubber/menu/accessibility choices.

## Core design constraints

- Keep playback session state, clock math, queue logic, and track selection
  independent of windowing, devices, and filesystem I/O so they run under
  Blood's deterministic simulation layers (`MemFs`, `Tasks.Deterministic`,
  `SimClock`, `verify`, and headless UI tests).
- Keep native bindings (`extern service`) behind narrow adapters with explicit
  symbol lists in `package.blood`. Release builds allow Apache-2.0, permissive,
  and dynamically linked LGPL libraries only.
- Enforce explicit bounds on untrusted media, subtitle, attachment, and playlist
  inputs before allocating or passing slices across FFI.
