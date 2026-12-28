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
  (`bobine [--] <file.mkv>`) entry points with headless, report, seek, pause,
  volume/mute, and second-open options. `cli/parse.blood` parses raw-byte
  arguments, positional and `--open-second` paths, `--` leading-dash handling,
  mode selection, option validation, `--ffmpeg-lib-dir`, and usage errors.
  Playback paths use raw `OsPath` bytes from `OsPath.from_owned_bytes`.
  `cli/pattern_check.blood` owns the desktop pattern window event loop,
  window-demo, and headless pattern verification. `cli/decode_check.blood` owns
  the `--probe-mkv` and `--decode-check` diagnostics.
- `main_tests.blood`: runs the `ui.app.Runner` lifecycle headlessly through
  `Runner.open_headless`, including image upload, replacement, pixel readback,
  release, quit teardown, sync-demo, ffv1-demo, and playback CLI parsing,
  raw-byte positional and `--open-second` paths, `--` leading-dash handling,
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
  deterministic CC0 reference film used by the decoder and compatibility
  checks.
- `COMPATIBILITY.md`: the compatibility status ladder, fixture matrix, and
  measured demux, decode, and headless film playback verification records.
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
- `resample/stereo.blood` / `resample/stereo_tests.blood`: streaming interleaved
  stereo sample-rate resampler with filter-tail flush.
- `pipeline/queue.blood` / `pipeline/queue_tests.blood`: bounded packet,
  picture, and PCM queues with byte caps, blocked-interrupt close, and stats.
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
  fallback on audio loss, scripted pause, seek, volume, and second-open options,
  headless UI tests, and player report and error formatting; see decision
  `0007`. The implementation is split into:
  - `types.blood`: player constants, FFmpeg status and runtime probe helpers,
    `PlayerError`, `PlayerConfig`, `PlayerReport`, `PlayerFilm`, error messages,
    and report formatting.
  - `probe.blood`: decoded-frame film probe validation.
  - `bridge.blood`: queue sizing and optional-queue helpers, `PlayerShared`
    mutex bridge, and clock and sample conversion math.
  - `video_worker.blood`: video decode state, decoder operations, hold-frame
    preroll and drain handling, and the video decode worker.
  - `audio_worker.blood`: replay ring, audio state, decoder operations, command
    and reply handling, and audio pause/resume.
  - `audio_loop.blood`: audio consume, feed, drain, write, and EOF handling.
  - `audio_worker_loop.blood`: the `player_audio_worker` loop.
  - `demux_worker.blood`: the `player_demux_worker` loop.
  - `ui_state.blood`: `PlayerWinId`, `PlayerMsg`, `PlayerState`, shell
    declaration, drawing, and input handling.
  - `ui_clock.blood`: audio health observation, clock anchoring and updates,
    silent fallback, and picture upload/presentation.
  - `audio_control.blood`: audio command queueing, startup failure, pause and
    resume commands, gap mode, intent reconciliation, and failure handling.
  - `audio_poll.blood`: `player_poll_audio_pending`.
  - `playback_step.blood`: pending actions, frame deadline scheduling,
    `player_playback_step`, drain-end checks, and `player_step`.
  - `runner.blood`: task cancellation, playback epochs, event loop, metadata and
    report building, the UI runner, and `run_player_alsa` /
    `run_player_fake_headless`.
  - `player_unit_tests.blood`, `player_live_tests.blood`,
    `player_audio_tests.blood`, and `player_edge_tests.blood`: shared test
    helpers, formatting and capacity checks, live playback and seeking, audio
    pause/resume/gap/sample-rate behavior, constrained-pool and timeout cases,
    corrupt extradata probing, and video-tail cases.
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
  `--probe-mkv` and `--decode-check` checks, non-UTF-8 `--decode-check` path
  check, negative `/usr/lib` rejection, LGPL library-swap check, headless
  playback checks for natural EOF, a paused seek, and a non-UTF-8 path,
  shellcheck, and full Nix `nix build` verification of `NEEDED` entries,
  FFmpeg store closure, and environment-free `--decode-check`.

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
- `./bobine --decode-check <path> [--ffmpeg-lib-dir DIR]` probes the FFmpeg
  runtime (using the optional explicit library directory, otherwise
  `BOBINE_FFMPEG_LIB_DIR` and the normal executable-relative search), opens the
  file through `MediaFile`, `MediaReader.File`, and `MkvDemuxer`, and decodes
  every H.264 video frame and AAC audio frame through the FFmpeg layers,
  retrying `NeedOutput` sends before draining both decoders to `.Eof`. It
  checks that video PTS values are strictly increasing and that video frames,
  audio frames, and a consistent audio sample rate are present when the file
  has an audio track. On success it prints one line with the path, avcodec and
  avutil versions, canonical library paths, avcodec license, video frame count,
  audio frame count, and sample rate. Invalid or rejected libraries (including
  `/usr/lib`), missing paths, demux errors, and decoder errors print a typed
  diagnostic to stderr and exit 1.
- `./bobine [--] <file.mkv> [--device NAME] [--ffmpeg-lib-dir DIR] [--volume N] [--mute] [--headless] [--play-to-end] [--duration-ms N] [--exit-at-ms N] [--pause-at-ms N] [--pause-ms N] [--seek-at-ms N] [--seek-to-ms N | --seek-delta-ms S] [--open-second PATH] [--open-second-at-ms N] [--report]`
  opens a single local H.264/AAC Matroska film and plays it through the UI
  event loop with the demux, video, and audio workers. Options map directly
  onto `PlayerConfig`; the `--` marker lets filenames start with `-`, and
  positional and `--open-second` paths keep raw OS bytes so non-UTF-8 names
  work. `--volume` accepts 0 to 100, `--seek-to-ms` and `--seek-delta-ms`
  require a positive `--seek-at-ms` and are mutually exclusive, and
  `--ffmpeg-lib-dir` must be non-empty. `--headless` uses an offscreen window
  and the real-time-paced fake audio layer; the visible path uses ALSA.
  `--report` prints the player report in the headless path, which runs
  automatically for `--headless`. `Space`/`K` pauses and resumes,
  `Left`/`Right`/`J`/`L` seek back and forward 5 seconds, `Up`/`Down` change
  volume, `M` toggles mute, `F` toggles fullscreen, and `Q`/`Esc` closes
  (leaving fullscreen first). Queue, report, and playback details live in
  `pipeline/player/` and decision `0007`. Invalid options, duplicate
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
