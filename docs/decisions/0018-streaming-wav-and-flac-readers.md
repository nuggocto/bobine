# 0018: Streaming WAV and FLAC readers and audio-only playback

## Context

Bobine previously required Matroska or MP4 containers with an H.264 video track and loaded FFmpeg dynamically even for audio playback. Playing lossless WAV/RF64 or FLAC recordings through whole-file decoders would allocate linearly with recording length, breaking bounded-memory playback on multi-hour recordings.

## Decision

Implement pure-Blood streaming demuxers and decoders for WAV/RF64 and FLAC with no FFmpeg dependency:

- **Streaming WAV/RF64 demuxer (`demux/wav/reader.blood`)** reads headers (`fmt `, `ds64` for RF64, optional `LIST/INFO` tags for title/artist/album), validates PCM and IEEE float formats, emits fixed 4,096-frame packets via positional reads, and computes sample-accurate seeks without buffering the file.
- **Streaming FLAC demuxer (`demux/flac/{metadata,reader}.blood`)** skips bounded ID3v2 headers (up to 1 MiB), parses `STREAMINFO`, `SEEKTABLE`, Vorbis comments, and bounded `PICTURE` cover art (`MAX_COVER_ART_BYTES` = 8 MiB), buffers audio in a reusable 64 KiB read window (growing up to 1 MiB only when needed for a large frame), and seeks via `SEEKTABLE` or bounded binary search (up to 32 steps).
- **Pure-Blood decoders (`codec/pcm.blood`, `codec/flac.blood`, `codec/flac_lpc.blood`)** implement `bobine.codec.AudioDecoder` (`AudioDecoder.Pcm` and `AudioDecoder.Flac`). FLAC decoding verifies frame header CRC-8 and frame CRC-16, supports constant, verbatim, fixed, and LPC subframes plus independent/left-side/right-side/mid-side stereo decorrelation, and outputs stereo `f32` samples matching the existing resampler and WSOLA pipeline.
- **Audio-only playback pipeline (`pipeline/player/`)** dispatches `AudioDecoder` by `AudioCodec` and calls `player_probe_ffmpeg_runtime` only when video is present or an audio track uses AAC. When `!film.has_video`, the player skips allocating video queues and spawning the video worker, marks video EOF immediately, completes seeks without waiting for a video frame, turns `StepFrame` into a safe no-op (`"No video track"`), clears any previous video `ImageId` when switching to audio-only, and renders a flat theme-colored audio-only canvas (`audio_only_view.blood`) displaying title, artist/album, format, sample rate, and channel layout.
- **Browser and desktop integration** add `.wav` and `.flac` (case-insensitive) to `os_path_is_media_name` and add `audio/wav;audio/x-wav;audio/flac;` to `packaging/linux/bobine.desktop`.

## Consequences

- WAV and FLAC playback opens and plays to EOF with zero FFmpeg runtime requirement (`BOBINE_FFMPEG_LIB_DIR=""`) and flat memory bounded by the stream window and codec scratch buffers.
- Existing pause, resume, bidirectional seek, speed scaling (`0.5x`-`2.0x`), volume/mute, queue, playlist, resume prompt, history, and `--private` behavior apply to audio-only files without a parallel code path.
- Mixed sessions transition cleanly across FLAC, WAV, MKV, and MP4 in either direction.
- Cover art is parsed and carried on `PlayerFilm` (`cover_art: Option<CoverArt>`), though the compact audio-only canvas currently displays text metadata and a flat decorative bars mark without decoding embedded images.
