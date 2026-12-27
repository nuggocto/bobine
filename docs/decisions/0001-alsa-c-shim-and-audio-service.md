# 0001 · ALSA C shim and audio service

- Status: accepted
- Date: 2026-12-27

## Context

Bobine needs PCM playback with played-frame position, latency reporting,
pause, drain, discard and an interruptible wait. Linux exposes ALSA, including
through `pipewire-alsa`, and Blood has no first-party audio-device output.

Binding `snd_pcm_*` directly from Blood would put ALSA's varargs accessors,
opaque parameter structs, symbol versions and error encoding in FFI code.
External audio libraries add another event loop, licence and dependency to
audit, and duplicate the device layer we already need to test.

## Decision

Wrap ALSA in a narrow C23 shim and expose it to Blood as an `AudioOutput`
service. The shim compiles against the system ALSA headers, keeps every
`snd_pcm_t` handle private and exports only the operations Bobine uses: open
and negotiate, write PCM, query played frames and latency, pause if supported,
drain, discard, interrupt and close. Blood owns the session, media clock,
queues and a fake in-memory `AudioOutput` for deterministic tests.

The shim runs on Linux only. Other platforms will provide their own adapter
behind the same service instead of inheriting ALSA assumptions.

## Trade-offs

`pipewire-alsa` does not reliably support `snd_pcm_pause`; `can_pause` may be
false and the pause call may fail. Bobine treats pause as a policy state
rather than a hardware feature. It stops feeding the device, reads the played
position, and either pauses the PCM when the backend allows it or discards the
queued device frames. Resume restarts from the played media position, so no
buffered sample repeats.

A blocked ALSA write or wait also has to wake for stop, seek and close. The
shim polls ALSA's poll descriptors together with an internal `eventfd`; the
Blood side writes to the descriptor to cancel a wait. This costs one extra
file descriptor and Linux-specific code, and the real-time path must never
touch it. In return, cancellation does not need signal handlers or a polling
timeout, and it does not depend on Blood's UI loop having file-descriptor
wakeups.
