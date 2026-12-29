# 0011 · Bounded WSOLA pumping and incremental EOF flush

- Status: accepted
- Date: 2026-12-29

## Context

Switching from 4x to 0.25x on an 8 kHz AAC stream left retained WSOLA input
that expanded to more device frames than the 250 ms PCM ceiling in one step.
The binary-search pump could not advance decoded staging when retained WSOLA
frames already exceeded the remaining room, so playback stalled. At EOF the
single-shot WSOLA tail flush also bypassed the ceiling and queued 12,288
pending device frames against a 12,000 frame limit.

## Decision

`WsolaScaler` gains output-capped stepping: `process_bounded` stops before the
next grain would exceed a caller-supplied output frame cap, `flush_bounded`
emits at most the cap while preserving partial tail state across calls, and
`has_pending_work` reports retained or flushable work. `process` and `flush`
remain thin wrappers over the bounded paths.

The audio pump first drains retained WSOLA input with empty-input bounded
calls, then feeds bounded decoded slices, recomputing the device-safe WSOLA
output cap from the remaining PCM room before each step. At EOF the worker
flushes WSOLA incrementally under that cap, flushes the resampler tail only
after WSOLA completes and room can fit it, and marks audio EOF only when both
tails and pending device PCM are empty. The 1.0x transition drains through the
same bounded linear path so bypass and speed-transition modes also respect
the cap.
