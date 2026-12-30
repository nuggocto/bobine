# 0015 · Focus-aware field scroll and chronological relative commands

- Status: accepted
- Date: 2026-12-29

## Context

Browser row clicks, replayed field clicks after blur, shortcut capture
backdrop presses, palette-to-browser drag handoffs, fullscreen escape,
shortcuts navigation, and repeated relative commands each depended on state
that was one render or one queue step stale. Browser rows carried only a
directory, blurred fields were hit-tested with a caret-derived scroll even
though they paint at zero scroll, and repeated speed/volume/audio-track commands
overwrote each other before replay.

## Decision

Browser rows carry a monotonically increasing browser session id stamped from
the committed session; refresh and open handoffs allocate the next id and
replay rejects entries from other sessions or directories. Query fields track
focus with focus/blur messages, and pointer clicks carry whether the field was
focused before the click so blurred clicks hit-test at zero scroll while
focused clicks use the painted stateless scroll formula. Pointer drag
ownership transfers from a handing-off palette to the browser.

Shortcut capture consumes backdrop pointer presses and re-focuses the capture
control. Escape with no open modal and pending modal work queues a chronological
fullscreen exit, and fullscreen state is tracked through the replay loop rather
than inferred from eager toggles. Shortcuts navigation queues behind pending
modal work and replays on the chronological shortcuts session. Speed steps
compose from the pending rate, volume steps accumulate as a signed count applied
as clamped 5% increments, and next-audio-track commands accumulate as a count
advanced modulo the track list.

## Consequences

Stale browser clicks cannot cross sessions, blurred-field clicks select what is
actually painted, capture focus survives backdrop clicks, hands off drags keep
their selection, fullscreen escape and queued shortcuts navigation keep the
batch's chronological outcome, and repeated relative commands preserve every
occurrence.
