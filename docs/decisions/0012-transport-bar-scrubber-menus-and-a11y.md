# 0012 · Transport bar, scrubber, menus, and accessibility

- Status: accepted
- Date: 2026-12-30

## Context

Playback controls must stay out of the video when idle, seek cleanly without
flooding the decoder, fit small viewports down to 320x180, and expose full
semantic metadata even though Blood `0.0.26` has Linux host limitations.

## Decision

- **Transport bar and auto-hide.** `transport_view.blood` draws the bottom bar
  over the video; `transport_wire.blood` arms a single 3-second `Shell.at`
  deadline while playing and clears it on hover, keyboard focus, active scrub
  or volume drags, open overlays or menus, pause, or idle. There is no periodic
  timer. A visually transparent 1 pt `transport-live` polite live region stays
  in the accessibility tree while the bar is hidden.
- **Scrubber and volume slider.** Both use `View.on_drag`. Scrubber drag updates
  `scrub_preview_ns` only and queues one seek on release; cancel clears preview
  without seeking. Unknown or zero duration disables scrubbing and exposes
  "Seek position unavailable" with `DISABLED` and "Duration unknown". Because
  Blood `0.0.26` keeps the `Button` role on clickable range controls, both
  sliders pass explicit textual values via `View.describe` alongside
  `describe_range`.
- **Responsive menus.** Audio Tracks, Playback Speed, and Overflow share
  `OverlayStack` `.Menu` so `Esc` closes a menu before leaving fullscreen.
  Speed switches to a 3x3 grid on compact or short (`< 480` pt) viewports,
  Overflow places the three theme buttons in one row below `420` pt, and Audio
  Tracks bounds visible rows with Prev/page/Next pagination and wheel scroll.
  Outside-panel pointer dismissal checks `player_transport_menu_rect(state)` on
  the root handler instead of adding clickable scrims. Menus wrap `Tab` and
  `Shift+Tab` directly between the first item and `Close`.
- **Effective state and repeat suppression.** Pending pause, speed, track, and
  volume actions drive labels and radio states through `player_transport_effective_*`
  helpers. Holding Space, Enter, or Escape after transport buttons, menus,
  resizes, or modal dismissals swallows OS key repeats.

## Consequences

Transport controls, menus, `Scene.a11y` semantics, and `ui.Tape` keyboard runs
are verified headlessly across 320x180 to 960x540 viewports. Remaining Linux
shell limits (AT-SPI bridge, OS drag-and-drop, hidden cursor, shell-owned
chords) are tracked in [docs/linux-host-gaps.md](../linux-host-gaps.md).
