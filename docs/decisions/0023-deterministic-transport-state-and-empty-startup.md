# Deterministic transport state and empty-argument startup

- Status: accepted
- Date: 2026-12-30

## Context

The player needs a transport bar whose visibility depends on pointer, focus,
scrub, overlay, menu, and playback state, plus labels and scrub conversions
that must be testable without I/O or wall-clock time. Bare `bobine` also has to
open a usable window with the Blood file browser instead of requiring a film
path before starting.

## Decision

`pipeline/player/transport_state.blood` owns the pure transport state,
visibility sync and pointer-idle hide delay, time/speed/sample-rate/track
formatting, scrub conversion, and display position calculation. It performs
no I/O and uses only explicit inputs (`has_film`, `playing`, `has_overlay`,
`now_runner_ns`).

`PlayerConfig` gains `open_empty`, and `pipeline/player/idle_loop.blood` adds
`player_idle_epoch` for an empty startup with zero media threads or periodic
timers. `player_run_ui` initializes an empty state with a paused monotonic
clock, a closed `PlaybackSession`, and an already-open `.FileBrowser` overlay
on `.`; the first frame focuses the browser query. Scripted `duration_at_ns`
and `exit_at_ns` deadlines are armed on that first frame and preserved across a
later `.Replace` into a probed film. CLI parsing defaults bare startup and
startup-safe options to `.Play` with no path while keeping window-demo options
on their window modes and rejecting film-only scripted flags without a path.

## Consequences

Transport behavior and idle startup run in deterministic tests, the player
keeps `runner.blood` within the source limit, and `bobine.desktop` can expose
the application with `NoDisplay=false` because bare launch opens the media
browser directly.
