# Benchmarks and allocation profile

All current measurements below were recorded on 2027-01-01 with
`scripts/bench-bobine.sh --ffmpeg-lib-dir /tmp/bobine-ffmpeg-lgpl-prefix/lib`
and `blood profile bobine.main --alloc --heap-live --no-checksum` (with
`--private`). Reproduce the run with:

```sh
./scripts/bench-bobine.sh --ffmpeg-lib-dir /tmp/bobine-ffmpeg-lgpl-prefix/lib
```

Pass `--quick` for short smoke durations. Pass `--skip-profile` to skip the
instrumented allocation profile.

## Machine configuration

| Field | Value |
| --- | --- |
| Commit / branch | `6ed81ebd0ba1a8957c49aa7d3d8fd6d8f635dc21` on `fiona` (pure-Blood AVX2 SIMD YUV/NV12, RGBA8 recycle pool, zero-copy `last_frame_rgba` swap, and event-driven paused wakeups) |
| Build flags | `blood build --opt 3 --lto thin` |
| Kernel | `Linux 7.3.10-arch1-1 x86_64 GNU/Linux` |
| Blood | `blood 0.0.30 (#b47e811c, store vintage #0a10e4f8)` |
| Clang | `clang version 23.1.7` |
| System FFmpeg (clip generation) | `ffmpeg version n9.1` |
| Runtime LGPL FFmpeg prefix | `/tmp/bobine-ffmpeg-lgpl-prefix/lib` (`libavcodec.so.62.11.100`, `libavutil.so.60.8.100`) |
| mpv | `mpv v0.42.0` (`libplacebo v7.387.0`) |
| VLC | `VLC version 3.0.24 Vetinari (3.0.24-0-g6de05adcba)` with `vlc-plugin-ffmpeg` (`Lavc63.24.100`) |
| CPU | `Intel(R) Core(TM) Ultra 9 288V` (8 cores, 1 thread/core) |
| GPU | `Intel Corporation Core Ultra 200V Series Processors Arc Graphics 130V/140V GPU (rev 04)` |
| VA-API driver | `VA-API 1.24 (libva 2.24.0)`, `Intel iHD driver for Intel(R) Gen Graphics - 26.3.5` |
| RAM | `30 GiB` |
| Display | `eDP-1`, `2880x1800@60.00 Hz` |
| Desktop session | `wayland / Hyprland` |
| Power mode | `powersave` |
| SSD | `nvme0n1`, `1.9T Micron_2500_MTFDKBA2T0QGN` (non-rotational) |
| Audio | `PulseAudio (on PipeWire 1.6.12)`, `alsa_output.pci-0000_00_1f.3-platform-skl_hda_dsp_generic.HiFi__Speaker__sink` |
| Cache state | Unprivileged run; warm userspace cache after 1 discarded warm-up run. Root `drop_caches` was unavailable, so cold page-cache launches were not measured. |

## Sizes

| Artifact | Bytes | MiB | Target | Status |
| --- | ---: | ---: | --- | --- |
| Release binary (`bobine`) | 13,234,480 | 12.62 | < 10 MiB (binary + assets) | Miss (+2.62 MiB) |
| `assets/` | 0 | 0.00 | (no `assets/` directory) | — |
| Compressed archive (`tar.gz -9`, binary + `LICENSE`) | 5,851,854 | 5.58 | Reported | — |
| LGPL FFmpeg runtime libraries (`libavcodec` + `libavutil`) | 6,003,792 | 5.73 | Reported | — |
| Clean install directory (binary + `LICENSE` + LGPL libs) | 19,249,717 | 18.36 | Reported | — |

The release binary misses the 10 MiB target (down 559 KiB / 572,408 B from
`13.17 MiB` on Blood `0.0.28`). `blood profile` reports `text 11.2 MiB` and
`stripped 11.9 MiB`. The binary bundles `pkg/ui`, `wgpu` bindings, `bsqlite`,
`pkg/image`, pure-Blood codecs, and the Blood runtime.

## Allocation profile and hot-path fixes

Command run by `scripts/bench-bobine.sh`:

```sh
BOBINE_FFMPEG_LIB_DIR=/tmp/bobine-ffmpeg-lgpl-prefix/lib \
  blood profile bobine.main --alloc --heap-live --no-checksum -- \
  --headless --private --play-to-end --no-resume \
  --ffmpeg-lib-dir /tmp/bobine-ffmpeg-lgpl-prefix/lib \
  fixtures/reference-h264-aac.mkv
```

`blood profile --sample` was not run because `perf` is not installed on this
host (`profile: perf not found`).

### Latest instrumented profile (`--private`, med of 6 + 1w)

| Metric | Latest run |
| --- | ---: |
| Wall time (instrumented) | 10,109.11 ms |
| Total heap allocations | 15.8K |
| Total allocated bytes | 33.6 MiB (2,224.9 B/alloc) |
| `buffer_copies` | 500 |
| Regime / IPC | `MIXED` / 1.92 |
| Peak live heap | 7.1 MiB |
| Live heap at exit (`--heap-live`) | 0 allocs / 0 B |
| Retained slab at exit | 6.0 MiB mapped (16.0 KiB kept) |
| Arena / region heap at exit | 0 B (peak 0 B) |

Top allocation sites in the latest run:

1. `22.5 MiB` (`1,921x`): `ui.Window.poll_window` (inside `pkg/ui`).
2. `2.2 MiB` (`550x`): `std.sys.telemetry_read_small` via
   `player_telemetry_accumulate`.
3. `1.3 MiB` (`6x`): `player_rgba_pool_acquire`
   (`pipeline/player/rgba_pool.blood:100`), down 98.0% from `65.9 MiB` (`300x`)
   before adding the bounded `PlayerRgbaPool` recycle pool and zero-copy
   `last_frame_rgba` swap (total session allocations fell 65.8% from `98.3 MiB`
   to `33.6 MiB`, and `player_record_recent_video_pts` now shifts in place with
   zero allocations).

### Historical before/after telemetry polling fix

Earlier, `pipeline/player/playback_step.blood` called
`player_telemetry_accumulate` on every UI poll tick (~200 Hz). Each call read
`/proc` and cgroup files (~110 KiB). Throttling only the periodic poll call to
500 ms (keeping pause/resume transition and exit samples unthrottled) cut
allocations from **167.9K / 316.7 MiB** (193.1 MiB from `telemetry_read_small`,
49,325x) to **15.5K / 96.7 MiB** (2.2 MiB, 550x) on the pre-`--private`
snapshot.

### Dialogue search over 10,000 indexed cues

`subtitles/index.blood` precomputes `lower_texts: Vec<str>` once when within the
64 MiB session decoded subtitle text budget, falling back to on-demand
`std.text.lower` when uncached. `study_filter_cues_into` reuses the caller's
`Vec<u64>` and skips cloning `track_key` when it is already selected.
`study_filter_cues_needle_into` takes a pre-lowercased needle.

Current run via `blood test playback/study_perf_tests.blood --release --show-output`
(21 queries across French, Japanese, and English: `quai`, `OÙ`, `café`, `駅`,
`待って`, `platform`, `zzzzmissing`):

| Path | Samples | Min | Median | Worst | Total / avg allocs | Total / avg bytes | Copies | Target |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | --- |
| `study_filter_cues_into` | 21 | 96 us | 116 us | 209 us | 12 / 21 (0.57) | 864 / 21 (41.1 B) | 0 | < 20 ms |
| `study_filter_cues_needle_into` (warmed) | 21 | 110 us | 135 us | 225 us | 0 / 21 (0.00) | 0 / 21 (0.0 B) | 0 | < 20 ms |

Historical pre-optimization reference numbers (measured once before
precomputing `lower_texts`, not re-run by `scripts/bench-bobine.sh`):

| Path (historical snapshot) | Samples | Min | Median | Worst | Avg allocs | Avg bytes |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `search_cues` before precomputation | 21 | 684 us | 714 us | 763 us | 10,009 | 684,189 B |
| `search_cues` after precomputation | 21 | 96 us | 109 us | 180 us | 9 | 28,189 B |

`scripts/bench-bobine.sh` enforces median `< 20,000 us` (20 ms) on
`study_filter_cues_into`. `playback/study_perf_tests.blood` guards warmed
filtering (including a 68-byte `ext:` heap-backed track key retaining, losing,
and regaining selection) with `@budget(max_heap_allocs: 0, max_buffer_copies: 0)`.

## Paired comparisons (Bobine vs mpv vs VLC)

Clips were generated in a temporary directory with `libx264 -preset ultrafast
-pix_fmt yuv420p -g 60 -keyint_min 60 -sc_threshold 0` and 48 kHz stereo AAC:
- 1080p60: `65 s`, `187,490,106 B`
- 4K60: `18 s`, `169,805,548 B`

Bobine ran with `--headless --private --no-resume` (full RGBA8 conversion
inside the offscreen UI loop). `mpv` ran with `--no-config --vo=null --ao=null`.
`vlc` ran with `--ignore-config --no-media-library --no-metadata-network-access
--vout=dummy --aout=dummy --avcodec-hw=<none|vaapi>`. Treat `mpv` and `vlc`
rows as reference points rather than identical rendering workloads.

### Launch to first frame (warm userspace cache, 10 alternating rotations)

Bobine samples `std.perf.now_ns()` at process entry (`launch_mono_ns`) and
records `first_frame_us` only after `ui.app.Runner` completes the step-draw
presentation pass (`session.dirty` transitions from `true` to `false` inside
`after_step_draw`). `mpv` times `--term-playing-msg`, and `vlc` times
`Received first picture` on `-vv` stderr (failing immediately if VLC logs an
unsupported codec). Process exit times are reported separately.

| Path | Decoder reported | Samples | Min | Median | Worst | Notes |
| --- | --- | ---: | ---: | ---: | ---: | --- |
| Bobine `--hwdec off` (`first_frame_us`) | `software (yuv420p)` | 10 | 85.05 ms | 107.76 ms | 122.79 ms | Pass (< 300 ms, post-draw) |
| Bobine `--hwdec off` (process exit) | `software (yuv420p)` | 10 | 1,601.38 ms | 1,623.83 ms | 1,644.21 ms | `--duration-ms 1500` |
| mpv `--hwdec=no` (first frame) | `no` | 10 | 75.36 ms | 100.74 ms | 113.88 ms | Time to `--term-playing-msg` |
| mpv `--hwdec=no` (process exit) | `no` | 10 | 530.81 ms | 566.04 ms | 582.85 ms | Separate from first frame |
| VLC `--avcodec-hw=none` (first frame) | `software` (`avcodec`) | 10 | 38.18 ms | 51.61 ms | 65.47 ms | Time to `Received first picture` (`--vout=dummy`) |
| VLC `--avcodec-hw=none` (process exit) | `software` (`avcodec`) | 10 | 1,171.04 ms | 1,190.50 ms | 1,199.29 ms | `--run-time=1 --play-and-exit` |
| Bobine `--hwdec auto` (`first_frame_us`) | `vaapi (nv12)` | 10 | 146.27 ms | 158.10 ms | 195.68 ms | Pass (< 300 ms, post-draw) |
| Bobine `--hwdec auto` (process exit) | `vaapi (nv12)` | 10 | 1,697.74 ms | 1,702.51 ms | 1,745.11 ms | `--duration-ms 1500` |
| mpv `--hwdec=vaapi` (first frame) | `vaapi` requested | 10 | 79.17 ms | 85.24 ms | 122.44 ms | `--vo=null` disables VA-API surfaces |
| mpv `--hwdec=vaapi` (process exit) | `vaapi` requested | 10 | 545.55 ms | 550.07 ms | 591.32 ms | Separate from first frame |
| VLC `--avcodec-hw=vaapi` (first frame) | `vaapi` (Intel iHD) | 10 | 97.31 ms | 111.85 ms | 128.17 ms | Active VA-API decode (`--vout=dummy`) |
| VLC `--avcodec-hw=vaapi` (process exit) | `vaapi` (Intel iHD) | 10 | 1,259.67 ms | 1,276.46 ms | 1,296.96 ms | `--run-time=1 --play-and-exit` |

Cold launch (< 1 s target) was not measured because unprivileged `drop_caches`
is unavailable.

### Warm seek (1080p60 indexed MKV, 10 alternating rotations)

Bobine timestamps `seek_dispatch_mono_ns` when `begin_seek` starts and records
`seek_complete_us` and `seek_frame_pts_ns` only after the first post-seek frame
for the new generation completes its step-draw presentation pass
(`--seek-at-ms 250 --seek-to-ms 5450 --duration-ms 1500`).
`scripts/bench-bobine.sh` asserts `seeks_completed >= 1`, numeric
`seek_complete_us`, and `5000000000 <= seek_frame_pts_ns <= 6000000000`.

For `mpv`, each rotation started a fresh `mpv` IPC session, waited until active
playback (`playback-restart` and numeric `time-pos`) before querying
`hwdec-current`, warmed a seek to `2.0 s`, and timed an exact seek to `5.45 s`.
For `vlc`, each rotation started `vlc --intf oldrc --rc-fake-tty -vv`, waited
for `Received first picture` and `Decoder wait done`, warmed `seek 2`, and
timed `seek 5` (VLC `oldrc` takes integer seconds, landing on the 5 s keyframe)
until `Decoder wait done`. Children were always terminated and reaped in
`finally`.

| Path | Decoder reported | Samples | Min | Median | Worst | Target (< 250 ms) |
| --- | --- | ---: | ---: | ---: | ---: | --- |
| Bobine `--hwdec off` (`seek_complete_us`) | `software (yuv420p)` | 10 | 67.52 ms | 80.71 ms | 87.67 ms | Pass (`10/10`, `seek_frame_pts_ns=5450000000`) |
| Bobine `--hwdec auto` (`seek_complete_us`) | `vaapi (nv12)` | 10 | 234.40 ms | 278.34 ms | 329.00 ms | **Miss** (`10/10`, `seek_frame_pts_ns=5450000000`) |
| mpv `--hwdec=no` IPC seek (`5.45 s`) | `hwdec-current=no` | 10 | 38.62 ms | 43.19 ms | 46.32 ms | Reference |
| mpv `--hwdec=vaapi` IPC seek (`5.45 s`) | `hwdec-current=no` | 10 | 19.08 ms | 40.79 ms | 49.82 ms | Reference (`--vo=null` fell back to SW) |
| VLC `--avcodec-hw=none` `oldrc` seek (`5 s`) | `software` (`avcodec`) | 10 | 49.03 ms | 61.69 ms | 96.15 ms | Reference (integer keyframe seek) |
| VLC `--avcodec-hw=vaapi` `oldrc` seek (`5 s`) | `vaapi` (Intel iHD) | 10 | 57.88 ms | 58.24 ms | 59.07 ms | Reference (integer keyframe seek, active VA-API) |

Software warm seek passes at 80.71 ms median (post-draw), and every run landed
at `5450000000` ns (`5.450 s`). Opt-in VA-API readback takes 278.34 ms median
on seek (re-opening/mapping VA surfaces and copying frames back to CPU memory),
missing the 250 ms target.

## Paused CPU (60 s steady window)

Sampled from `/proc/<pid>/stat` (`utime + stime`) over 60.00 seconds after a
1.5 s settle window, asserting the process stayed alive both before and after
sampling. Note that Bobine keeps transport controls visible while paused
(`pipeline/player/transport_state.blood`), so this measurement includes the
visible paused bar rather than hidden controls.

| Player | Decoder | CPU seconds | Wall seconds | CPU (% of 1 core) | Peak RSS (`VmHWM`) | Target | Status |
| --- | --- | ---: | ---: | ---: | ---: | --- | --- |
| Bobine (`--headless --private`) | `software (yuv420p)` | 0.070 s | 60.00 s | **0.117%** | 154.35 MiB | < 1% | Pass |
| mpv (`--vo=null --ao=null`) | `no` | 0.010 s | 60.00 s | 0.017% | 130.62 MiB | Reference | — |
| VLC (`--vout=dummy --aout=dummy`) | `software` (`avcodec`) | 0.000 s | 60.00 s | 0.000% | 51.77 MiB | Reference | — |

## Sustained playback

Bobine reports internal timestamp A/V sync (not an external flash/tone camera
recording).

| Clip / duration | Decoder path | Decoded / rendered / dropped | Underruns | Sync verdict | Sync med / p95 / max | CPU % | Peak RSS |
| --- | --- | --- | ---: | --- | --- | ---: | ---: |
| 1080p60 / 60.15 s | `software (yuv420p)` | 3,604 / 3,600 / 0 (0.00%) | 0 | **within 40 ms** | 2.42 / 3.78 / 19.69 ms | 62.61% | 155.92 MiB |
| 1080p60 / 60.20 s | `vaapi (nv12)` | 3,604 / 3,600 / 0 (0.00%) | 0 | **within 40 ms** | 2.49 / 3.89 / 6.43 ms | 68.73% | 167.97 MiB |
| 4K60 / 15.11 s | `software (yuv420p)` | 903 / 900 / 0 (0.00%) | 0 | **within 40 ms** | 4.49 / 8.19 / 9.62 ms | 96.73% | 290.94 MiB |
| 4K60 / 15.20 s | `vaapi (nv12)` | 444 / 444 / 0 (0.00%) | 0 | **over 40 ms** | 3,271.43 / 6,332.97 / 6,692.06 ms | 74.72% | 247.68 MiB |

With pure-Blood AVX2 SIMD YUV420p/NV12 conversion (`video/yuv.blood`,
`video/nv12.blood`) and bounded RGBA8 buffer recycling
(`pipeline/player/rgba_pool.blood`), single-threaded software playback now
sustains real-time **4K60** (900/900 frames, 0 dropped, 0 underruns, 4.49 ms
median / 9.62 ms max A/V offset, 96.73% CPU) as well as 60 s **1080p60**
(62.61% CPU, 155.92 MiB RSS). Opt-in `--hwdec auto` also stays `within 40 ms`
over 60 s at 1080p60 (6.43 ms max, 68.73% CPU), though VA-API CPU readback
still lags at 4K60 (~29.2 fps) and on warm seeks (278.34 ms), so `--hwdec off`
remains the default. See
[decision 0021](decisions/0021-vaapi-nv12-and-gpu-import-evaluation.md).

## 100 open/close cycles after warm-up

Single-process loop in `pipeline/player/player_stability_tests.blood`
alternating `fixtures/reference-h264-aac.mkv` (LGPL FFmpeg) and
`fixtures/reference-ffv1-pcm.mkv` (pure Blood) through `player_probe_film`:
10 warm-up cycles (`0..10`) followed by 100 measured cycles (`10..110`, 110
total). This covers demux, decode probe, and subtitle open/close; it does not
create or tear down GPU windows. Reading `/proc/self/fd` or `/proc/self/statm`
fails the test explicitly if unavailable.

| Metric | After warm-up (cycle 10) | After 100 measured cycles | Delta | Status |
| --- | ---: | ---: | ---: | --- |
| Process RSS (`/proc/self/statm`) | 10,044 KiB | 10,084 KiB | +40 KiB | Pass |
| Open descriptors (`/proc/self/fd`) | 62 | 62 | 0 | Pass |

## Remaining misses and unmeasured items

- **Binary size:** `12.62 MiB` (`13,234,480 B`) vs `< 10 MiB` target.
  Compressed `.tar.gz` is `5.58 MiB`.
- **VA-API warm seek and 4K60 readback:** opt-in `--hwdec auto` warm seek is
  `278.34 ms` median (vs `< 250 ms` target) and 4K60 VA-API readback runs at
  ~29.2 fps (`over 40 ms`); default `--hwdec off` software passes both
  (`80.71 ms` warm seek, real-time 60 fps 4K60 `within 40 ms`).
- **Cold page-cache launch:** unprivileged `drop_caches` is unavailable.
- **CPU sampling (`--sample`):** `perf` is not installed on this host.
- **GPU window open/close stability:** the 100-cycle test covers demux, decode
  probe, and subtitle open/close, not GPU window creation/teardown.
- **Two-hour uninterrupted 1080p60 run:** not part of a single automated
  benchmark pass; covered by daily dogfooding.
- **External flash/tone recording sync:** sync numbers above use internal
  timestamps, not an external common clock recording.
