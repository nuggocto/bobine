# 0019: Additional containers, pure-Blood FFV1, and expanded LGPL codecs

## Context

Bobine previously supported Matroska and MP4 with H.264/AAC plus streaming WAV and FLAC audio. Extending playback to WebM (VP9/Opus, AV1/Opus), Matroska (HEVC Main/AAC, FFV1/PCM), AVI (MJPEG/PCM), MP3, Ogg Vorbis, and Ogg Opus required new container readers, decoder adapters, player dispatch, and accurate timestamp trimming while keeping the LGPL dynamic-loading boundary intact and avoiding FFmpeg when all active tracks decode in pure Blood.

## Decision

Keep container parsing and lossless FFV1/PCM/FLAC decoding in pure Blood, and add the remaining lossy video and audio decoders through the existing explicit-path LGPL FFmpeg `dlopen` adapter:

- **Pure-Blood demuxers (`demux/detect.blood`, `demux/mp3/`, `demux/ogg/`, `demux/avi/`, and `demux/mkv/codecs.blood`).** Magic-byte detection routes MKV, WebM, MP4, WAV, FLAC, MP3, Ogg, and AVI through `MediaDemuxer`.
  - `demux/mp3/` skips ID3v2 headers and ID3v1 footers, parses ID3v2 tags, reads `Xing`/`Info`/`VBRI` headers for gapless delay/padding and validated duration, and resolves seek frame offsets via a bounded anchor cache and 16-frame bit-reservoir preroll.
  - `demux/ogg/` validates page CRC-32 checksums, enforces per-stream page sequence continuity across open and packet reads, parses Vorbis comments and `OpusHead` (`pre_skip`, `80 ms` seek preroll), and binary-searches pages past `seek_granule`, walking backward to a clean complete page boundary if the candidate ends mid-packet. `demux/ogg/vorbis_setup.blood` parses Vorbis setup mode blockflags so every Vorbis packet carries exact `pts_ns` computed from `(prev_bs + curr_bs) / 4`. For Opus, every packet carries exact `pts_ns` with `pre_skip` subtracted, and EOS packets where `page_granule - current_granule` is shorter than the packet emit positive `discard_padding_ns` so trailing padding is trimmed.
  - `demux/avi/` parses `hdrl`/`strh`/`strf`, `LIST/INFO`, and `idx1` indices (both movi-relative and file-absolute) for MJPEG video and PCM audio with sequential fallback.
  - `demux/mkv/codecs.blood` extends Matroska/WebM support to `V_MPEGH/ISO/HEVC`, `V_VP9`, `V_AV1`, `V_FFV1` (including stripping VFW `BITMAPINFOHEADER` wrappers), `A_OPUS`, `A_VORBIS`, `A_MPEG/L3`, `A_FLAC`, and `A_PCM/INT/LIT`, reporting `doc_type == "webm"` as `ContainerFormat.Webm`.
- **Pure-Blood FFV1 decoder (`codec/ffv1_decoder.blood`).** `VideoDecoder.Ffv1` wraps `ffv1.Decoder` for 8-bit 4:2:0 frames and converts straight into Bobine's planar YUV420p buffers without calling FFmpeg.
- **Expanded LGPL FFmpeg stack (`scripts/build-ffmpeg-lgpl.sh`, `codec/ffmpeg/codec_ffmpeg.c`).** The pinned FFmpeg `8.0.1` build enables `hevc`, `vp9`, `libdav1d` (BSD-2-Clause, AV1), `mjpeg`, `mp3`/`mp3float`, `vorbis`, and `libopus` (BSD-3-Clause, Opus). The audit script enforces `LC_ALL=C`, checks `CONFIG_GPL`/`CONFIG_NONFREE`/`CONFIG_VERSION3` are off, allows `(NEEDED)` entries only from `libavutil`, `libdav1d`, `libopus`, `libc`, `libm`, `libpthread`, and `libdl`, and verifies that `libdav1d` and `libopus` depend only on `libc`, `libm`, `libpthread`, `libdl`, `libgcc_s`, and `ld-linux-x86-64`.
- **Multi-codec player and CLI dispatch (`pipeline/player/`, `cli/decode_check*.blood`).** `PlayerFilm`, `PlayerState`, and `PlayerReport` carry `video_codec` alongside `audio_codec`. `video_worker.blood` and `video_decode.blood` use the `bobine.codec.VideoDecoder` service instead of raw FFmpeg calls, dispatching `.Ffv1` to `VideoDecoder.Ffv1` and `.H264 | .Hevc | .Vp9 | .Av1 | .Mjpeg` to `VideoDecoder.Ffmpeg`. `probe.blood` calls `player_probe_ffmpeg_runtime` only when video needs FFmpeg or any probed audio track uses `.Aac | .Mp3 | .Vorbis | .Opus`. Sample-accurate standalone containers and variable-block `.Vorbis`/`.Flac` tracks set `frame_samples = 0`, while 1 ms quantized Matroska/WebM fixed-frame tracks (`.Aac`, `.Pcm`, `.Opus`) retain their full frame grid for seek snapping. `demux_worker.blood` applies the same non-blocking seek audio queue offer to `.Webm` as `.Mkv`.
- **Browser and desktop integration (`browser/dir_reader.blood`, `packaging/linux/bobine.desktop`).** File filtering adds `.webm`, `.avi`, `.mp3`, `.ogg`, `.oga`, `.opus`, and `.m4a` (case-insensitive), and the desktop entry adds the matching MIME types.

## Consequences

- `fixtures/reference-ffv1-pcm.mkv` opens, seeks, and plays 36 video frames and 72,000 audio frames to EOF with `BOBINE_FFMPEG_LIB_DIR=""`.
- `fixtures/reference-stereo.opus` trims both its 312-sample front `pre_skip` and its 648-sample EOS `discard_padding`, playing exactly 72,000 frames (1.500 s at 48 kHz).
- `fixtures/reference-hevc-aac.mkv`, `fixtures/reference-vp9-opus.webm`, `fixtures/reference-av1-opus.webm`, `fixtures/reference-mjpeg-pcm.avi`, `fixtures/reference-stereo.mp3`, and `fixtures/reference-stereo.ogg` play to EOF within the 40 ms sync target (where video is present) and support pause, resume, bidirectional seeking, and mixed-format queue transitions.
- `--decode-check` accepts all supported video and audio codecs, including pure-Blood FFV1/PCM without FFmpeg.
- Because `libdav1d` and `libopus` are external shared libraries linked by `libavcodec.so.62`, distributions must ship them alongside the LGPL FFmpeg prefix and keep their BSD-2-Clause and BSD-3-Clause notices.
