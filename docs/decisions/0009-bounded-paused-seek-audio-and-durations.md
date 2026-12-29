# 0009 · Bounded paused-seek audio and presentation-order durations

- Status: accepted
- Date: 2026-12-28

## Context

A paused seek into a sparse or reordered video track can need more than 64
interleaved audio packets before the target picture is decoded. The demux
worker previously buffered those packets in an 8,192-packet deferred queue,
exceeding the 64-compressed-packet-per-track budget. Reordered MP4 tracks with
variable frame durations also took packet durations from raw `stts` decode
deltas, so composition-order frames reported wrong presentation durations.

## Decision

The demux worker keeps compressed audio strictly inside the single 64-packet
`audio_pkt_q`. During a paused seek epoch, once that queue is full and the
target picture has not been delivered, the worker offers the packet
non-blockingly and drops it when the queue is full, setting
`paused_audio_needs_realign` on `PlayerShared`. Once the target picture is
delivered the worker returns to normal backpressure. On resume, the paused
realign path starts a clean seek at the paused target so audio restarts in
sync without any buffered surplus.

For MP4 tracks with `ctts` composition offsets, packet durations are computed
from the next strictly greater presentation timestamp in a bounded ±32-sample
window around the sample index, falling back to the edit end, track end, or
raw `stts` delta for the final presentation frame. Tracks without `ctts` keep
the direct `stts` delta.

The media clock reconciles audio EOF before pending pause, resume, or speed
actions execute, anchors on the final audio position in both playing and
draining states when picture time remains, and only reports drain input once
all active streams have hit EOF. Draining sessions also accept pause and
resume. The first picture presented after a playing seek evaluates its A/V
sync offset against the seek target when its PTS precedes it.
