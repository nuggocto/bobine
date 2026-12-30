# Transport bar, scrubber, menus, and accessibility

- Status: accepted
- Date: 2026-12-30

## Context

The player needs visible playback controls that stay out of the picture when
idle, an interactive seek scrubber that does not flood the decode pipeline,
track, speed, and utility menus that stay inside a 320x180 window, and
semantic accessibility for every control. Linux host gaps in Blood `0.0.26`
limit what reaches the desktop, so the app side must be verifiable headlessly.

## Decision

**Transport bar and auto-hide.** `transport_view.blood` draws the bottom bar
over the video. `transport_state.blood` owns the pure visibility rules and
deadline timestamps; `transport_wire.blood` syncs a single `Shell.at` deadline
while playing (3 s) and clears it on hover, keyboard focus, scrubbing, overlay,
menu, pause, or idle. There is no periodic timer. When the bar is hidden,
`transport-live` stays in the accessibility tree as a visually transparent
1 pt text node with `describe_live_polite()` and `describe_label(live_status)`
so status changes remain announceable without painting over the video.

**Scrubber.** The scrubber uses `View.on_drag` with `Start`, `Move`, `End`, and
`Cancel`. Drag updates only `scrub_preview_ns`; the single seek is queued on
`End`, and `Cancel` clears the preview without seeking. Keyboard Left, Right,
Shift+Left/Right, Home, and End reuse the existing seek and scrub commands.
Slider range semantics use `describe_label("Seek position")` and
`describe_range` in seconds, plus `View.describe(0u8, "MM:SS / MM:SS")` because
Blood `0.0.26` retains the `Button` role on clickable range controls and
delivers the explicit textual value through `Scene.a11y`. When duration is
absent or zero, drag and Home/End absolute seeks are disabled and the node
exposes "Seek position unavailable" with `DISABLED` and "Duration unknown".
Transport position follows the media clock while playing or draining after
video EOF, while paused stepping still shows exact last-shown PTS. Batched
absolute and relative seeks compose chronologically and clamp to duration.

**Menus.** Audio Tracks, Playback Speed, and Overflow menus share the
`OverlayStack` `.Menu` slot, so Escape closes a menu before leaving
fullscreen. Menu height and width come from a shared deterministic layout:
Speed uses the 3x3 grid whenever compact or `vp_h < 480`, Overflow uses the
three-button theme row whenever compact or `vp_h < 420`, and the Audio Tracks
menu bounds its visible track rows to the remaining viewport height with a
Prev/page/Next pagination row and wheel scrolling. Pointer and wheel routing
lives on `"player-root"`/`"overlays"`: clicks outside
`player_transport_menu_rect(state)` close the menu, clicks inside panel padding
are ignored, and menu buttons remain above the panel. `"overlays"` is zero-sized
when no overlay is open so it is not a Tab stop; the scrim and panel background
no longer have `on_input`, and `"root"`/`"transport-bar"` handlers moved to the
root handler.

**Effective state and guards.** Pending pause, speed, and audio-track actions
drive labels and radio selection through `player_transport_effective_*`
helpers. Effective playing derives from session state and intent, so Seeking
honors intent and Ended Play replays from 0 ns with intent Play. Volume
percentages round to the nearest integer. Transport menu, scrub, and
reveal/focus messages are no-ops while the file browser or command palette is
open or modal operations are pending. Audio track selection clears earlier
queued Next Track steps so batched menu and shortcut commands stay
chronological. Viewport and container keyboard focus skips inert input
containers per Blood's Tab projection rules; transport menus instead wrap
`Shift+Tab` from the first focusable item directly to `menu-close` and `Tab`
from `menu-close` back to the first item, taking held wrap-key repeats so
traversal never stops on the transport `overlays` container.

**Verification.** `player_transport_tests.blood`,
`player_transport_v1b_tests.blood`, `player_transport_v6_tests.blood`,
`player_transport_v7_tests.blood`, `player_transport_v10_tests.blood`, and
`player_a11y_tape_tests.blood` cover
auto-hide, hover, focus, scrubbing, unknown-duration guards, menus and viewport
fit including the 760 pt extended-control threshold, audio pagination and
wheel scroll, modal guards, effective state, Ended replay, video-EOF timeline
advance, batched seek/track ordering, inert Tab containers, empty-launch
startup, a live multi-audio fixture, delivered `Scene.a11y` values and range
marks, repeat-key suppression, authoritative scene pointer hover, shortcut
capture and pending-shortcuts repeat suppression, scripted seek clamping and
live mute/speed announcements, direct transport-menu Tab/Shift+Tab wrapping
between the first item and `Close`, and `ui.Tape` keyboard navigation with
`FakeShell` and `OutlineText`.

## Consequences

Transport, menu, and accessibility behavior run deterministically without a
display. Live Linux AT-SPI announcements, OS drag-and-drop, hidden cursor
support, and shell-owned chord forwarding stay blocked on Blood; see
`docs/linux-host-gaps.md`. The transport bar uses one deadline timer instead
of polling, and the scrubber queues at most one seek per gesture.
