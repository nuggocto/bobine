# 0010 · Bounded decoded audio staging and frozen terminal clock

- Status: accepted
- Date: 2026-12-29

## Context

Slow playback of a low-rate AAC stream expands a single decoded chunk far
beyond the 250 ms device PCM budget: an 8 kHz stereo AAC block at 48 kHz and
0.25x expands from 1,024 source frames to 24,576 device frames. Draining the
last WSOLA grain also needs the decoded frames still awaiting budget before its
tail is flushed.

After a drain finishes, the media clock stayed unpaused at `.Ended`, so later
controls extrapolated media time past the last picture. A track switch after a
1.5 s presentation could therefore resume from the wall-clock time instead of
1.5 s, and a relative seek after EOF used the extrapolated position.

## Decision

The audio worker keeps trimmed source-rate decoded frames in a bounded staging
buffer (`decoded_pending`/`decoded_head_frames`). `consume_frame` appends to
that staging buffer and pumps WSOLA plus the resampler only while the device
queue has room. The pump reserves one WSOLA grain (plus resampler rounding)
and binary-searches the largest source slice whose worst-case device output
fits in the remaining room. It stops when no safe step fits and resumes on the
next loop after the writer drains pending PCM. Packets are decoded only when
staging is empty and the queue is below the ceiling. EOF drains the decoder
into staging first and flushes the WSOLA/resampler tail only once staging and
pending PCM are empty.

The player records the audio EOF media position when audio ends. On
`finish_drain` it freezes the media clock and session position at the terminal
position: the last shown picture end when present, raised to the final audio
position when audio ran longer than video. `player_audio_refresh_clock_now`
does not extrapolate an `.Ended` clock, preserving that position for track
switches and relative seeks.
