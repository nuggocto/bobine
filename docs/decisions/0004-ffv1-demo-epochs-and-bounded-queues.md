# 0004 · FFV1 demo generation epochs and bounded queues

- Status: accepted
- Date: 2026-12-28

## Context

The compressed video demo runs encode, decode/convert, and resampled audio
workers at the same time as the window event loop. Each stage can be faster or
slower than the others, a seek has to replace every stage without mixing old
and new streams, and the UI thread must never block on a worker.

## Decision

Each generation epoch owns fresh bounded packet and picture queues, a command
and reply channel pair, an audio bridge, and three scoped `PoolTasks` workers.
The encoder blocks on a full packet queue and sleeps in 10 ms slices while
paused after producing the initial frame so it does not keep filling the
packet queue. Short pauses still include in-flight worker settle time, while
the 1% idle CPU target is measured over a 60-second average. The decoder
blocks on a full picture queue, and the UI only uses non-blocking receives.
The UI peeks the front picture PTS with `peek_picture_pts` and pops due frames
with `try_recv_due_picture`, leaving future pictures inside the queue so no UI
lookahead buffer exists outside it. Picture queue capacity is derived from the
frame size so two worker YUV buffers, one decoder RGBA buffer, one UI RGBA
buffer, and every queued RGBA picture stay within the 256 MiB video memory
ceiling; large frames reduce the queue to a single ready picture. Any committed
seek closes every old queue, stops and joins all three old workers, releases
their handles, and starts a fresh epoch at the new position. Epoch teardown
polls worker completion through `Shell.at` so UI events stay responsive while
waiting for all old workers to exit before opening the replacement generation. A paused seek
polls `Shell.at` for the decoded target picture without blocking the event loop,
presents it, and goes idle without starting audio. `audio_task` is forked first,
the video workers yield on constrained pools (`<= 3` threads) so encoding cannot
starve audio open or video decoding, and seek open/start plus pause/resume audio
command acknowledgments inside
the event loop are polled non-blockingly via `Shell.at`. Initial startup waits
for the initial audio open probe before opening the playback loop and blocks
once for the first start reply.

The audio worker opens the device, builds a 44.1 kHz to negotiated-rate
`StereoResampler`, and writes non-blocking PCM under the 250 ms queue cap while
pacing with `Channel.recv_timeout`. It blocks on command receive only while
paused, so paused CPU stays low and native `poll()` never runs on a pool task.
`MonoResampler` buffers its lookahead before emitting time-aligned output sample
zero, so clock samples use zero resampler delay and startup and post-seek
clocks advance identically per played device frame. Software pause retains
unplayed resampled frames in a bounded circular replay ring instead of resetting
the filter, so resuming at any fractional resampling boundary continues
bit-for-bit without repeating or skipping samples.

If replacement audio fails to open or start on seek, the old workers still join
first, then playback continues in silent fallback with a monotonic clock and a
silent video epoch that keeps encode and decode workers running without an
audio worker.

## Trade-offs

Replacing epochs instead of draining in place costs a short per-seek startup
pause inside the same window. That is simpler to reason about than tagging
buffers across a live swap, and it matches how the sync demo replaces its
audio worker on seek.
