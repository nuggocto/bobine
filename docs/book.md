# Bobine engineering book

Bobine is an offline-first desktop media player written in Blood (`0.0.25`). The
product specification and acceptance criteria live in [PROJECT.md](../PROJECT.md).
This book tracks how the codebase is set up, structured, and operated today.

## Toolchain and host setup

Bobine pins Blood `0.0.25` in `package.blood` (`toolchain: "0.0.25"`), kept
separate from Bobine's own package version (`0.0.1`).

### Linux x86_64 prerequisites

Building and running the desktop window requires:

- Blood `0.0.25` with its matching `std-store`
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
  lockfile (`ui`, `ui.app`, `audio`, and `ffv1` from Blood `v0.0.25`, plus the
  ALSA C shim).
- `main.blood` + `cli/{parse,decode_check,pattern_check}.blood`: `main.blood`
  owns CLI dispatch and the tone, sync-demo, ffv1-demo, and direct film playback
  (`bobine [--] <file.mkv|file.mp4>`) entry points with headless, report, seek,
  pause, volume/mute, second-open, playback-speed, and audio-track options.
  `cli/parse.blood` parses raw-byte arguments, positional and `--open-second`
  paths, `--` leading-dash handling, mode selection, option validation,
  `--ffmpeg-lib-dir`, speed bounds (`--speed-milli`, `--speed-at-ms`,
  `--speed-to-milli`), audio track selection (`--audio-track`,
  `--switch-audio-at-ms`, `--switch-audio-track`), and usage errors. Playback
  paths use raw `OsPath` bytes from `OsPath.from_owned_bytes`.
  `cli/pattern_check.blood` owns the desktop pattern window event loop,
  window-demo, and headless pattern verification. `cli/decode_check.blood` owns
  the `--probe-mkv` and `--decode-check` diagnostics, with `--decode-check`
  accepting MKV or MP4 through `MediaDemuxer` and counting frames overlapping
  the edit start via `cli/decode_check_video.blood` packet-duration tracking.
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
  EOF drain, and close invariants.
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
  - `ui_state.blood`: `PlayerWinId`, `PlayerMsg`, `PlayerState`, shell
    declaration, drawing, and input handling.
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
  - `runner.blood`: task cancellation, playback epochs, event loop, metadata and
    report building, the UI runner, and `run_player_alsa` /
    `run_player_fake_headless`.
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
  Blood `0.0.25` lacks a usable `Thread.spawn` path for this worker, so the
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
- `./bobine [--] <file.mkv|file.mp4> [--device NAME] [--ffmpeg-lib-dir DIR] [--volume N] [--mute] [--headless] [--play-to-end] [--duration-ms N] [--exit-at-ms N] [--pause-at-ms N] [--pause-ms N] [--seek-at-ms N] [--seek-to-ms N | --seek-delta-ms S] [--open-second PATH] [--open-second-at-ms N] [--speed-milli N] [--speed-at-ms N --speed-to-milli N] [--audio-track ID] [--switch-audio-at-ms N --switch-audio-track ID] [--report]`
  opens a single local H.264/AAC Matroska or MP4 film and plays it through the
  UI event loop with the demux, video, and audio workers. Options map directly
  onto `PlayerConfig`; the `--` marker lets filenames start with `-`, and
  positional and `--open-second` paths keep raw OS bytes so non-UTF-8 names
  work. `--volume` accepts 0 to 100, `--seek-to-ms` and `--seek-delta-ms`
  require a positive `--seek-at-ms` and are mutually exclusive, and
  `--ffmpeg-lib-dir` must be non-empty. `--speed-milli` sets the initial speed
  from 250 to 4000 thousandths (default 1000); `--speed-at-ms` and
  `--speed-to-milli` script a speed change and must be used together.
  `--audio-track` selects an initial audio track number;
  `--switch-audio-at-ms` and `--switch-audio-track` script an audio track
  switch and must be used together. `--headless` uses an offscreen window and
  the real-time-paced fake audio layer; the visible path uses ALSA. `--report`
  prints the player report in the headless path, which runs automatically for
  `--headless`. `Space`/`K` pauses and resumes, `Left`/`Right`/`J`/`L` seek
  back and forward 5 seconds, `Up`/`Down` change volume, `M` toggles mute,
  `A` cycles the audio track, `[`/`]` lower and raise playback speed, `.`
  steps one frame while paused, `F` toggles fullscreen, and `Q`/`Esc` closes
  (leaving fullscreen first). Queue, report, and playback details live in
  `pipeline/player/` and decisions `0007` and `0008`. Invalid options, duplicate
  paths, and mode conflicts print an actionable diagnostic to stderr and exit 2.
  Missing files and decode errors print an actionable diagnostic to stderr and
  exit 1.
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
