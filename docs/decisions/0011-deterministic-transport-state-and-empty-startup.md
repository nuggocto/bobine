# 0011 · Deterministic transport state and empty-argument startup

- Status: accepted
- Date: 2026-12-30

## Context

The transport bar's visibility depends on pointer hover, keyboard focus, active
drags, open overlays, menus, and playback state. Its labels and scrub math need
to run deterministically without I/O or wall-clock calls. Bare `bobine` also
needs to open a usable window with the file browser instead of exiting on a
missing path argument.

## Decision

`pipeline/player/transport_state.blood` owns pure transport state, visibility
sync and hide deadlines, time/speed/sample-rate/track formatting, scrub
conversion, deterministic menu rectangles, and display position math using only
explicit inputs (`has_film`, `playing`, `has_overlay`, `now_runner_ns`).

`PlayerConfig` includes `open_empty`, and `pipeline/player/idle_loop.blood`
provides `player_idle_epoch` for empty startup with zero media threads and no
periodic timers. `player_run_ui` starts with a paused monotonic clock, a closed
`PlaybackSession`, and `.FileBrowser` open on `.`; the first frame focuses the
search field. Scripted `duration_at_ns` and `exit_at_ns` timers arm on that
first frame and survive `.Replace` into a probed film. Bare startup and
startup-safe flags default to `.Play` with no path, while film-only scripted
flags still fail without a film path.

## Consequences

Transport rules and empty startup run in deterministic headless tests, and
`packaging/linux/bobine.desktop` sets `NoDisplay=false` because launching from
a desktop menu opens directly into the file browser.
