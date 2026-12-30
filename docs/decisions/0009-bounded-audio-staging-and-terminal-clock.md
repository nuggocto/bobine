# 0009 · Bounded audio staging, WSOLA pumping, and terminal clock

- Status: accepted
- Date: 2026-12-29

## Context

Three bounded-memory and timing issues showed up together on slow speeds,
reordered MP4 tracks, and sparse paused seeks:

1. A paused seek into a sparse or reordered video track can need more than 64
   interleaved audio packets before the target picture decodes. Buffering those
   packets outside the queue breaks the 64-packet-per-track bound.
2. Playing a low-rate AAC stream at 0.25x expands a single 1,024-frame block to
   over 24,000 device frames at 48 kHz, exceeding the 250 ms device PCM cap
   (12,000 frames). Switching from 4x to 0.25x or flushing the WSOLA tail at
   EOF could also overflow that cap.
3. Reordered MP4 tracks with `ctts` offsets reported decode-order `stts` deltas
   instead of presentation durations, and finishing a drain left the media
   clock advancing past the final picture.

## Decision

- **Paused-seek audio shedding.** Compressed audio stays inside the single
  64-packet `audio_pkt_q`. While a paused seek still waits for its target
  picture and `audio_pkt_q` is full, the demux worker drops the excess packet
  and sets `paused_audio_needs_realign` on `PlayerShared`. On resume, Bobine
  runs a clean realign seek at the paused target instead of holding unbounded
  audio.
- **Bounded staging and output-capped WSOLA.** Decoded source-rate frames live
  in a bounded staging buffer (`decoded_pending`). `WsolaScaler` exposes
  `process_bounded`, `flush_bounded`, and `has_pending_work`. Each pump step
  drains retained WSOLA input first, then binary-searches the largest source
  slice whose worst-case device output fits in the remaining room under the
  250 ms PCM cap. Packets decode only when staging is empty and queue room
  remains. EOF drains decoded staging first, flushes WSOLA incrementally under
  the cap, flushes the resampler tail last, and signals audio EOF only when
  all tails and queued PCM are empty.
- **Presentation durations and frozen terminal clock.** For MP4 tracks with
  `ctts`, sample duration comes from the next strictly greater PTS within a
  ±32-sample window, falling back to edit end, track end, or raw `stts`. Audio
  EOF reconciles before pause, resume, or speed controls, anchors the clock on
  the final audio position while picture time remains, and freezes the clock on
  `finish_drain` at the later of the final picture end and final audio
  position. Subsequent track switches and relative seeks start from that frozen
  position.
