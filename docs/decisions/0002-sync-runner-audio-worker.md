# 0002 · Sync runner audio worker

- Status: accepted
- Date: 2026-12-27

## Context

The synchronized picture and sound runner needs a long-lived audio writer beside
the UI thread. Blood `0.0.25` does not offer a `Thread.spawn` path that fits this
worker, and a bare UI thread poll would either busy-spin or block the audio
loop.

## Decision

Run the audio writer in a scoped `std.tasks.PoolTasks` fork with a bounded
command channel and a bounded reply channel. Shared progress lives behind
`Shared<Mutex<AudioBridge>>` and carries the playback generation, so the UI
ignores updates from stale or stopped workers.

The worker only calls non-blocking `write_f32`. It never calls blocking native
`wait_ready` on `PoolTasks`; when the device buffer cannot accept more PCM or the
queue reaches its limit, it waits with `Channel.recv_timeout` for a short bounded
interval. That yields the pool carrier cleanly, including under
`BLOOD_THREADS=1`, and control messages wake it immediately. Suspend recovery
retries (`-ESTRPIPE` / `-EAGAIN`) are also paced outside C via
`Channel.recv_timeout`, bounded before declaring the device lost. `wait_ready`
stays in the audio module for main-thread callers such as tone playback.

The queued PCM limit is 250 ms computed from the negotiated sample rate and
enforced independently of the device buffer size. Before each write the worker
queries the current device delay, subtracts it from the limit, and caps the
write slice to the remaining budget.

On a committed seek the old worker scope, bridge, and channels are torn down and
joined before a fresh bridge, channels, and worker are spawned at the target
frame. A paused seek opens the replacement worker paused without starting audio.
The worker scope and channels are never reused across generations.

The bridge tracks two separate counters: `frames_played` on the media timeline
for the clock, and `device_frames_consumed` for real device progress from the
current worker. Seek targets and silent fallback never inflate device progress,
and `last_update_mono_ns` advances only when device frames advance or audio
starts or resumes, so a stalled device keeps accumulating elapsed time. The
runner records A/V offset samples only for live audio with real device progress
and skips silent fallback intervals. The sync report requires rendered frames,
real device progress, and at least one valid A/V sample before claiming a
verdict of `within 40 ms` or `over 40 ms`; otherwise it reports `unmeasured`.

Underrun errors from writes, position queries, and pause or resume immediately
mark a new underrun epoch and count before any follow-up query, so a transient
interrupted query cannot hide an underrun from UI recovery. The UI detects
either an epoch change or an underrun count increase, reports the interruption,
rebases the clock on the consumed position, and returns through buffering.
Pause, resume, and seek anchor the clock at a fresh timestamp taken after the
worker reply, teardown, or timeout, preserving the frozen position or seek
target.

The fake output layer stays deterministic by default. Headless sync runs opt
into real-time pacing, track peak queued delay, and wake blocked waits on
interrupts instead of spinning.

## Trade-offs

Each committed seek opens a fresh device handle and worker scope, so the seek
handshake pays one open and close instead of reusing stale buffered audio. The
short channel wait bounds idle latency to at most one period or 10 ms while
keeping CPU low. Fail-closed command timeouts and failed replacement workers
switch playback to the silent monotonic clock instead of risking stale PCM.
