# 0007 · Film playback pipeline

- Status: accepted
- Date: 2026-12-28

## Context

Bobine plays a local H.264/AAC Matroska file in the desktop window while the
UI thread stays responsive to keyboard input, seeks, volume changes, and
window events. Demuxing, video decoding, RGBA conversion, audio decoding,
resampling, and device writes all run at different speeds. A seek has to
replace every stream without mixing frames or samples from the old position,
a paused seek has to land on the exact target frame without starting audio,
and opening a second file must not interrupt the current film until the new
file is known to be usable.

## Decision

Each playback generation uses three scoped `std.tasks.PoolTasks` workers:
demux, video decode/convert, and audio decode/resample/write. The UI thread
runs the window event loop and polls queues non-blockingly. The audio worker
is forked first; the demux and video workers wait on `audio_init_done` so a
slow device open cannot block the UI, and a timed-out open marks audio init
done while stopping the late worker so video workers still run. Workers yield
their pool token on constrained pools so audio setup and writes are not
starved. Packet and picture queues are bounded, and picture queue capacity is
derived from the frame size so two worker YUV buffers, two RGBA buffers, and
queued pictures stay under the 256 MiB video memory ceiling; decoded frame
dimensions must also match the probed container dimensions and that ceiling
before any YUV resize or RGBA allocation.

Every queued item, including EOF, carries its generation. The UI ignores
frames and EOF markers from stale generations. A committed seek or a
successful replacement closes every old queue, stops and joins the old
workers, and starts a fresh generation at the new target. The target is
clamped to zero, and a seek near the end drains the remaining frames and
advances to `Ended` exactly once.

Video seeks decode forward from the preceding cue without converting every
preroll frame to RGBA. The demux worker seeks to the target minus the track's
`SeekPreRoll`, skips only pre-cue video packets, and forwards every audio
packet from the sought cluster onward. The video worker keeps the latest
frame at or before the target in a YUV plane buffer, and only a frame that
can land presents an RGBA picture. If the target falls between frames, the
held YUV frame is the frame covering the target and is converted when the
next frame proves the target was passed. A paused seek only completes after
that target picture is actually uploaded, and a picture timeout fails the
seek instead of reporting success.

Audio seeks remember that the demuxer already subtracted `CodecDelay` from
packet timestamps. The audio worker builds its resampler and replay ring from
the validated decoded sample rate once the first AAC frame arrives, snaps sought
packet PTS onto the probe-derived AAC frame grid within one container
timestamp tick, tracks a continuous decoded sample index across frames so
millisecond-quantized packet PTS does not drift, applies per-packet discard
padding, and trims only samples whose media timestamp precedes the target.
Paused seeks pre-roll packets through the decoder without device writes until
the anchor reaches the target. When an audio start anchor is waiting on packets,
a timestamp gap, or natural EOF (delayed first audio, a paused seek into a
video-only tail, or a resume before audio arrives), the worker acknowledges
start and resume at the target and the UI enters a temporary monotonic clock at
the target without marking an interruption or permanent fallback. When a
decoded frame after a timestamp gap arrives more than 100 ms ahead of the
continuous timeline, the audio worker holds it without writing device PCM and
the UI runs video monotonically until the live UI media clock reaches the gap
end, even after video EOF; the worker then anchors at that frame timestamp and
bumps a rebase epoch that switches the UI clock back to audio-master time.
Natural audio EOF
is excluded from stall and device-loss handling, so pausing or seeking in the
video tail keeps live audio available. Software pause keeps unplayed resampled
frames in a bounded replay ring, so resuming continues from the exact device
frame without resetting the resampler. `GainRamper` applies the squared-percent
volume curve and mute as a 128-frame anti-click ramp; partial device writes
roll back the ramp so samples the device did not take do not consume ramp
steps. Live A/V offsets use sampled audio position and the media clock; a
failed or lost audio device falls back to a silent monotonic clock while video
keeps playing. Silent video with a positive first frame PTS anchors the clock
at that first picture instead of waiting at zero.

Pause and resume intent is reconciled against the audio worker whenever an
in-flight audio command completes and on every UI tick, so scripted pauses
that land during open or seek still pause audio and render the current frame.
Resuming while a paused seek is still in flight keeps the play intent, clears
the paused-target hold, and completes the seek into playing with the clock and
audio resumed.
A second open probes the replacement path asynchronously on a scoped task
that lives for the whole session instead of one playback generation. The probe
trial-opens both decoders, decodes at least one video frame and one audio frame
(when present) from the container, skips decoded video once the video frame
validates to search a bounded 65,536-packet window for delayed first audio, and
rejects mismatched frame dimensions or invalid decoded sample rates before the
new film can displace the current one.
The task polls for a request and the UI polls its result through a timer
without blocking; an in-flight probe survives a seek that replaces the playback
generation. Only a successful probe stores `pending_film` and requests a
replacement, while a failed probe records `second_open_failed` and leaves the
current film playing with its workers and audio intact. Report timing records
one end timestamp when the whole session exits, and decoded video frames use a
shared counter that is not gated on the audio generation.

The CLI exposes the pipeline as `bobine [--] <file.mkv>`. Paths are kept as
raw `OsPath` bytes from `std.path.OsPath.from_owned_bytes`, so leading-dash
names and non-UTF-8 names work without text conversion. Playback options map
directly onto `PlayerConfig`; `--headless` uses an offscreen window with the
real-time-paced fake audio layer, and `--seek-to-ms` or `--seek-delta-ms`
uses checked millisecond-to-nanosecond conversion before building the
config.

The Nix package builds offline in the sandbox. `ffmpeg-lgpl` compiles pinned
FFmpeg 8.0.1 shared `libavcodec`/`libavutil` with only H.264 and AAC enabled
and audits `config.mak`, `readelf` `NEEDED` entries, and `pkg-config`
prefixes during the build. The Blood package cache is a fixed-output
derivation pinned by the recursive SHA-256 of the fetched cache, with its
46 MiB bare git mirror removed after `blood pkg fetch`; the compile-time
default FFmpeg directory points into the store while the binary keeps no
FFmpeg `NEEDED` entry and loads libraries through the dlopen adapter.

## Trade-offs

Replacing a generation costs a short seek startup pause and copies queued
packets, but it removes cross-generation mixing bugs and avoids locking live
streams. Keeping a held YUV frame costs a second pair of YUV planes per
video worker; the memory ceiling accounts for them, and seek preroll avoids
RGBA work on frames that are discarded immediately. Decoding audio preroll
from the cue cluster costs more CPU on seeks and paused seeks, but avoids a
systematic timestamp offset and keeps MDCT history warm. The Nix package-cache
hash must change whenever `package.lock` changes, and stripping the git
mirror means only the locked content-addressed packages are available
offline. Headless playback shares the same worker, seek, volume, and report
code as the window path, but real ALSA device behavior still needs a host
with audio hardware.
