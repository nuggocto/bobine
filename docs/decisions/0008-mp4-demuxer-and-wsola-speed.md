# 0008 · MP4 demuxer, rotation, audio track switching, and WSOLA speed

- Status: accepted
- Date: 2026-12-28

## Context

Bobine played only Matroska files at normal speed through one audio track.
Local MP4 files are common and carry useful metadata that the player must read
itself: sample tables, edit lists that trim AAC codec delay, display matrices
for rotated phone video, variable-frame-rate timing, and multiple audio tracks
that can differ in sample rate. The player also needs playback speed changes
and audio track switching without desynchronizing video, audio, and the media
clock. Adding `libavformat` would undermine the pure-Blood, bounded, testable
container layer, and adding a native time-stretcher would add another dynamic
library dependency.

## Decision

### Bounded streaming MP4 demuxer

`demux/mp4/reader.blood`, `tables.blood`, and `types.blood` implement a
pull-based ISO BMFF / MP4 demuxer over `MediaReader`. `Mp4Demuxer.open` scans
top-level box headers from offset zero to find `ftyp`, the first `moov`, and
any `moof`, without reading payloads. It validates the `ftyp` major and
compatible brands, requires `ftyp` first and a `moov` with a non-empty video
track, and charges every parsed box header and payload against
`DemuxLimits.max_metadata_bytes`. Only the bounded `moov` payload is buffered
into memory; `mdat` is never buffered. Packets are read by computed file offset
from `MediaReader` only when `next_packet` returns them, and each packet size is
checked against `max_packet_bytes` before allocation.

`moov` parsing reads `mvhd`, then each `trak`: `tkhd`, `edts`/`elst`, and
`mdia` (`mdhd`, `hdlr`, `minf`, `stbl`). The `tkhd` matrix is decoded into one of
four upright rotations when it is a unit-scale 0, 90, 180, or 270 degree
transform with a positive determinant; shears, reflections, non-unit scales,
and other transforms fail with `UnsupportedTransform`. Edit lists support version 0 and version 1 with at
most one empty edit and one media edit at rate 1.0, and record both the empty
edit offset and the media time so audio timestamps shift and codec delay can be
applied. `stbl` parsing handles `stsd` sample entries (`avc1`, `avc3`, `mp4a`),
`avcC` configuration and SPS/PPS-derived colour, `pasp` sample aspect ratio,
`colr` with `nclx`/`nclc` colour tags, `esds` AudioSpecificConfig with
multi-byte descriptor lengths, `stts` time-to-sample runs, `ctts` signed
composition offsets in versions 0 and 1, `stss` sync samples, `stsc`, `stsz`
and `stz2` sizes, and `stco`/`co64` chunk offsets. Every parsed table entry,
track record, and chunk record is charged against the metadata budget before
allocation or retention, and counts are bounded by `max_tracks` and the
metadata ceiling.

Encrypted or compressed tracks fail closed with
`EncryptedOrCompressedTrack` when an `encv`/`enca` sample entry or a `sinf`
box is seen. Any fragmented content is rejected with
`FragmentedNotSupported` when a top-level `moof` or a `mvex` box inside `moov`
appears, even if `moov` carries initial samples; there is no fragmented
`moof`/`traf` sample reader. Edit lists with only empty edits and no media edit
are rejected with `UnsupportedTransform`. Nesting is bounded by `max_nesting`, dimensions by
`max_video_dim` on both `tkhd` and sample-entry dimensions, packets by
`max_packet_bytes`, and malformed or truncated boxes fail with typed `DemuxError`
values instead of partial state.

`demux/container.blood` adds the unified `MediaDemuxer` enum. `detect_container_format`
reads the first bytes of the file and dispatches on magic: EBML `1A 45 DF A3`
selects `Mkv`, and a leading box with `ftyp` at offset 4 selects `Mp4`; anything
else fails with `UnsupportedDocType`. `MediaDemuxer` forwards info, track lists,
primary track selection, audio track selection, seek, and packet reads to the
MKV or MP4 demuxer, and `ContainerFormat`/`ContainerInfo` keep player and CLI
code container-agnostic. The player probes, decodes, seeks, and switches audio
tracks through this interface; `--decode-check` also opens through it.

### Upright rotated presentation

`video/rotate.blood` rotates RGBA8 frames clockwise for 0, 90, 180, and 270
degrees into a caller-supplied destination buffer, with checked size arithmetic
and no internal allocation. `rotated_dims` reports the swapped dimensions for
quarter turns. The player passes the container rotation through the probe into
the video worker, rotates the converted RGBA frame before upload, and uses the
rotated width and height in the report and in `fit_rect`. `fit_rect` swaps the
source width and height (and reciprocates the sample aspect ratio) for 90 and
270 degree rotations, so the on-screen rect matches the upright frame. The
rotated fixture decodes a yellow left bar that lands at the top of the upright
frame. The video memory ceiling counts a reusable rotation scratch for ordinary
frames; when a rotated RGBA frame would exceed 32 MiB, the worker converts one
luma row at a time with small chroma and row buffers instead, keeping peak
decoded video memory under the 256 MiB ceiling even at 4096x4096.

### Multi-sample-rate audio track switching

The player keeps every AAC audio track from the probe in `PlayerFilm`, including
each track's codec private bytes, channel count, sample rate, seek preroll,
codec delay, and decoded frame geometry. Initial selection applies the chosen
track before the first generation starts. A scripted or keyboard switch checks
that the requested track number exists, rejects unknown tracks with
`switch_rejected` without stopping playback, and otherwise calls
`PlaybackSession.switch_track`. That begins a normal seek at the current
media position, which tears down the old workers, queues, audio device
handle, and worker channels, and starts a fresh generation using the new
track's decoder configuration. A track at 44.1 kHz and a track at 48 kHz
therefore never share an audio worker. When the replacement generation's
audio worker starts, the UI rebases the media clock through
`MediaClock.rebase_audio` so the new generation's sample rate and anchor are
used instead of mixing old and new audio timebases.

### Stereo-linked WSOLA speed

`resample/wsola.blood` is a pure-Blood waveform-similarity overlap-add
time-scaler for interleaved stereo `f32` samples. It allocates its Hann
window, input buffer, overlap buffer, and mono search buffer once at
construction. At `1000` thousandths (1.0x), `process` copies input samples
directly to the output with zero delay and no overlap-add, and `flush` emits
nothing, so normal playback remains bit-exact. At other rates from `250` to
`4000` thousandths, a window of about 21 ms (clamped to 256–2048 frames and
rounded to even) is split into half-window synthesis hops, and each hop
searches within a quarter-window radius for the candidate whose mono-averaged
waveform best correlates with the natural continuation. Both channels use the
same chosen offset, so stereo imaging and sample-identical left/right channels
are preserved. Rate changes via `set_rate_milli` preserve buffered input and
the overlap tail while switching synthesis to the new rate.

The player audio worker applies WSOLA to decoded source frames before the
resampling stage when the speed is not 1.0x, flushes the remaining grains at
audio EOF, and includes the scaler delay in the reported pipeline delay so
audio position accounting stays accurate. `MediaClock.set_rate_milli` validates
the same 250–4000 range, anchors the current media position at the change
instant, and scales subsequent audio-master time by the new rate. Scripted
speed changes and the `[`/`]` keyboard controls publish a sequenced speed
request instead of discarding decoded audio: the worker waits for a clean
empty pending buffer, switches WSOLA in place, and records the exact switch
frame; the UI then splits the clock at that frame, timing frames before it at
the old rate and frames after it at the new rate. During a leading audio gap
the worker holds raw source-rate PCM and scales it at gap release with the
current speed, and the gap rebase anchors the clock on raw output frames
without subtracting the resampler delay. Paused targets inside a leading video
edit complete blank immediately and release any stale displayed frame. A small transition queue
handles consecutive changes and is cleared on seek or generation changes,
keeping video pacing, audio output, and the A/V sync report consistent without
dropping samples. The Nix package still links no native resampler or
container library.

## Trade-offs

The pure-Blood MP4 demuxer supports only non-fragmented progressive files with
complete `moov` sample tables and rejects encrypted tracks, unsupported
matrices, and any fragmented `moof`/`mvex` input rather than attempting
recovery. Buffering `moov` costs up to the 64 MiB metadata ceiling, but `mdat`
payloads stay out of memory and the same limits bound hostile files. Rotating
RGBA pixels costs a copy per frame only when rotation is non-zero. Audio track
switching pays a seek startup and worker teardown, which is the same bounded
generation path used for seeks and avoids cross-sample-rate state leakage.
WSOLA adds CPU work only when the speed differs from 1.0x and keeps 1.0x
playback bit-exact and allocation-free.
