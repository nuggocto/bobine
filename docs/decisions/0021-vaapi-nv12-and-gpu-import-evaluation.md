# 0021: VA-API NV12 readback and GPU import evaluation

## Context

Bobine decodes H.264, HEVC, VP9, AV1, and MJPEG through an explicit-path LGPL
FFmpeg `8.0.1` adapter (`codec/ffmpeg/codec_ffmpeg.c`). Hardware decoding was
added behind `HwdecMode` (`Off`, `Auto`, `Vaapi`) using `dlopen`-loaded VA-API
symbols (`av_hwdevice_ctx_create`, `av_hwframe_transfer_data`) and a SIMD
NV12-to-RGBA8 converter (`video/nv12.blood`).

Before treating VA-API as the foundation for higher resolutions, we wired
`--hwdec auto|vaapi|off` into the CLI, `--decode-check`, player video worker,
rotated strip converter, player report, and pipeline inspector, then measured
software YUV420p against VA-API NV12 readback on real 1080p60 and 4K60 clips.

## Decision

1. **Default to `--hwdec off` (software YUV420p) with opt-in `--hwdec auto` and
   `--hwdec vaapi`.** VA-API->NV12 CPU readback regresses 4K paused seeks,
   320x180 seek speed, and 1080p60 CPU usage until zero-copy GPU texture import
   removes the `vaGetImage` + `av_frame_copy` readback and CPU conversion.
   Pure-Blood FFV1 ignores `hwdec`
   and stays on `VideoDecoder.Ffv1`. When `BOBINE_VAAPI_DEVICE=/dev/null`, `""`,
   or an unusable render node is selected, `Auto` falls back to software YUV420p
   while `Vaapi` fails with `DecoderError.UnsupportedFormat`.
2. **Convert NV12 in Blood (`bobine.video.nv12_to_rgba8`) on the existing
   RGBA8 presentation path.** Large rotated frames (> 32 MiB RGBA8) use a
   row-at-a-time NV12 strip converter (`player_video_convert_rotated_strip_nv12`)
   so memory stays bounded alongside the YUV420p strip path.
3. **Do not implement zero-copy Vulkan/DMA-BUF GPU import right now.** The
   pinned Blood `0.0.28` `pkg/ui` package accepts CPU RGBA8 slices through
   `Window.upload_image` and `Window.replace_image` and exposes no Linux
   external-texture or DMA-BUF import API. Bypassing `pkg/ui` to manage raw
   Vulkan external memory, DRM format modifiers, and per-driver sync fences
   carries high maintenance cost that is not justified until the UI layer
   supports external textures.

## Copy accounting per frame

Each row counts payload bytes and read+write memory traffic consistently. Note
that `codec_ffmpeg.c` configures `thread_count = 1` (single-threaded software
decoding). On VA-API readback, `libavutil/hwcontext_vaapi.c` calls `vaGetImage`
(1.5 B/px into a mapped staging image) followed by `av_frame_copy` (3.0 B/px
read+write into `sw_frame`), so pooling `sw_frame` alone cannot remove that
internal copy. Rotated frames add another `rotate_rgba8` read+write pass.

| Stage | Software YUV420p (R+W) | VA-API NV12 readback (R+W) |
| --- | ---: | ---: |
| GPU VA-API surface -> mapped image (`vaGetImage`, write) | 0.0 B/px | 1.5 B/px |
| Mapped image -> CPU `sw_frame` (`av_frame_copy` in FFmpeg, read+write) | 0.0 B/px | 3.0 B/px |
| `AVFrame` -> Blood `Vec<u8>` stride-strip `memcpy` (`codec_ffmpeg.c`, read+write) | 3.0 B/px | 3.0 B/px |
| Per-frame `Vec.filled` zero-fill before conversion (`video_worker.blood`, write) | 4.0 B/px | 4.0 B/px |
| Blood SIMD conversion read (`nv12_to_rgba8` / `yuv420p_to_rgba8_simd`) | 1.5 B/px | 1.5 B/px |
| Blood SIMD conversion write to RGBA8 | 4.0 B/px | 4.0 B/px |
| Screenshot `last_frame_rgba` copy (`ui_clock.blood`, read+write) | 8.0 B/px | 8.0 B/px |
| `Window.replace_image` RGBA8 -> wgpu staging upload (read+write) | 8.0 B/px | 8.0 B/px |
| **Total post-decode memory traffic (unrotated)** | **28.5 B/px** | **33.0 B/px** |

At `1920x1080` (2.07 Mpx), one NV12 frame is 3.11 MB (186.6 MB/s at 60 fps) and
one RGBA8 frame is 8.29 MB (497.7 MB/s at 60 fps). At `3840x2160` (8.29 Mpx),
one NV12 frame is 12.44 MB (746.5 MB/s at 60 fps) and one RGBA8 frame is
33.18 MB (1,990.7 MB/s at 60 fps).

## Measurements

Machine: `shrek`, Arch Linux `7.3.10` x86_64, Intel Core Ultra 9 288V, Intel
Graphics LNL with Intel iHD driver `26.3.5` (VA-API `1.24`), Blood `0.0.28`,
LGPL FFmpeg `8.0.1` prefix at `/tmp/bobine-ffmpeg-lgpl-prefix/lib`, release
binary built with `blood build --opt 3 --lto thin`. Clips are 5-second,
300-frame, 60 fps `testsrc2` MKVs generated with `libx264`, `libx265`, and
`libsvtav1` in `yuv420p`.

### `--decode-check` (median of 3 runs)

`--decode-check` runs `bobine.video.nv12_to_rgba8` on every NV12 frame to
exercise the conversion path, whereas software YUV420p skips RGBA8 conversion
in `--decode-check`. These numbers reflect that asymmetry.

| Clip | `--hwdec off` (ms / fps) | `--hwdec auto` (ms / fps) |
| --- | ---: | ---: |
| `1080p60-h264.mkv` | 549.4 ms / 546.1 fps | 5,307.1 ms / 56.5 fps |
| `1080p60-hevc.mkv` | 1,117.2 ms / 268.5 fps | 4,785.6 ms / 62.7 fps |
| `1080p60-av1.mkv` | 892.9 ms / 336.0 fps | 4,942.4 ms / 60.7 fps |
| `4k60-h264.mkv` | 2,270.7 ms / 132.1 fps | 13,490.1 ms / 22.2 fps |
| `4k60-hevc.mkv` | 4,535.5 ms / 66.1 fps | 11,719.2 ms / 25.6 fps |
| `4k60-av1.mkv` | 3,882.1 ms / 77.3 fps | 12,239.9 ms / 24.5 fps |

### Headless playback (`--headless --private --play-to-end --report`)

Both paths perform full RGBA8 conversion and report 300/300 decoded and
rendered frames with 0 drops.

| Clip | `--hwdec off` wall / CPU | `--hwdec auto` wall / CPU |
| --- | ---: | ---: |
| `1080p60-h264.mkv` | 5,099.3 ms / 70.5% | 5,147.1 ms / 90.9% |
| `1080p60-hevc.mkv` | 5,104.6 ms / 80.1% | 5,127.6 ms / 85.6% |
| `1080p60-av1.mkv` | 5,114.0 ms / 73.5% | 5,140.5 ms / 90.2% |
| `4k60-h264.mkv` | 9,472.8 ms / 122.4% | 13,845.6 ms / 87.4% |
| `4k60-hevc.mkv` | 12,147.9 ms / 119.6% | 14,917.6 ms / 98.9% |
| `4k60-av1.mkv` | 12,634.9 ms / 119.1% | 13,707.6 ms / 94.7% |

### `ffmpeg` baseline (no RGBA8 conversion, 300 frames)

| Clip | `ffmpeg` sw | `ffmpeg` VA-API GPU-only | `ffmpeg` VA-API + `hwdownload` |
| --- | ---: | ---: | ---: |
| `1080p60-h264.mkv` | 202.0 ms / 1,485.4 fps | 438.6 ms / 684.0 fps | 1,408.7 ms / 213.0 fps |
| `1080p60-hevc.mkv` | 286.5 ms / 1,047.2 fps | 351.3 ms / 854.1 fps | 1,364.4 ms / 219.9 fps |
| `1080p60-av1.mkv` | 633.4 ms / 473.7 fps | 449.7 ms / 667.2 fps | 936.8 ms / 320.2 fps |
| `4k60-h264.mkv` | 483.2 ms / 620.8 fps | 1,297.9 ms / 231.1 fps | 2,867.4 ms / 104.6 fps |
| `4k60-hevc.mkv` | 682.0 ms / 439.9 fps | 936.6 ms / 320.3 fps | 3,146.9 ms / 95.3 fps |
| `4k60-av1.mkv` | 1,851.6 ms / 162.0 fps | 1,065.7 ms / 281.5 fps | 3,223.3 ms / 93.1 fps |

Even on a 320x180 H.264 clip (300 frames), `av_hwframe_transfer_data`
dominates Intel iHD wall time: `ffmpeg` takes 87.7 ms for 1 VA-API frame
versus 50.9 ms software, and 421.9 ms for 300 VA-API frames versus 81.9 ms
software (~1.1 ms/frame readback cost). In Bobine's `codec_ffmpeg.c`, the
320x180 clip runs in 20.2–30.7 ms with `--hwdec off` and 597.6–650.6 ms with
`--hwdec auto`.

## Consequences

- At 1080p60, both `--hwdec off` and `--hwdec auto` keep up with real-time
  playback (300/300 rendered, 0 dropped). `--hwdec auto` uses more CPU
  (85.6–90.9% vs 70.5–80.1%) because CPU readback (`vaGetImage` +
  `av_frame_copy`) plus conversion costs more than single-threaded software
  decoding (`thread_count = 1`) on this CPU.
- At 4K60, `--hwdec auto` lowers CPU utilization by 20–35 percentage points
  (87.4–98.9% vs 119.1–122.4%), but neither path reaches real-time 60 fps in
  headless playback. Software takes 9.5–12.6 s and VA-API readback takes
  13.7–14.9 s for 5.0 s of video.
- In `ffmpeg`, VA-API GPU-only decoding already beats software on 4K60 AV1
  (1,065.7 ms vs 1,851.6 ms), and `hwdownload` alone adds 1.6–2.2 s at 4K60.
- The existing `live paused seek before audio gap holds post-gap audio until its
  PTS` test stays at `past_gap.duration_ms = 800` ms under the default
  `--hwdec off` software path; under opt-in VA-API readback the paused seek
  decodes the 211-packet `7.0 s` fixture with per-frame readback overhead
  before audio crosses the 5.18 s gap, which is why `--hwdec off` remains the
  default until zero-copy GPU texture import eliminates the `vaGetImage` +
  `av_frame_copy` readback and CPU conversion.

## When to revisit GPU import

Revisit zero-copy Vulkan/DMA-BUF import when all three conditions hold:

1. `pkg/ui` provides a Linux external-texture / DMA-BUF import API with
   explicit DRM modifier and synchronization fence handling.
2. Real-time 4K60 (including 10-bit P010 HDR) still misses the 16.67 ms frame
   budget after eliminating the per-frame `sw_frame` unref and stride-strip
   `memcpy` inside `codec_ffmpeg.c`.
3. Re-running this benchmark suite shows lower frame time and lower CPU/power
   draw than both software decoding and pooled NV12 readback.
