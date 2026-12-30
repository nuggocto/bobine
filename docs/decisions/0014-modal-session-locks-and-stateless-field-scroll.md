# 0014 · Modal session locks and stateless field scroll

- Status: accepted
- Date: 2026-12-29

## Context

Stale palette row clicks could still act in a later palette session, because
activation commands carried only a command id. Eager palette activation during a
non-empty modal queue closed or opened overlays before replay had interpreted
earlier queued keys, breaking the modal barrier and leaving orphan overlays.
Shortcuts open/dismiss, repeated toggle commands, and live pointer drags were
also reasoned from the latest eager state instead of the chronological replay,
and replayed field clicks used a persistent `TextField.line.scroll` instead of
the stateless scroll the field painter uses.

## Decision

Palette sessions carry a monotonically increasing session id stamped into row
clicks; replay allocates or adopts the id when a palette opens and ignores
activation commands whose id does not match the active session. While the
modal queue is non-empty, palette activation only queues its command and keeps
the current palette barrier and focus; eager overlay transitions happen only
when the queue is empty.

Browser, palette, and shortcuts sessions are replayed from committed-open
snapshots with chronological open/dismiss operations, and end-of-replay
reconciliation makes open flags and overlay visibility agree. Repeated
mute/fullscreen/pause toggles XOR within a batch. Pointer drag state survives
modal refresh/open replay and clears only on pointer up, dismissal, or when its
session ends closed.

Field hit-testing builds a fresh probe with scroll zero, shapes it with the host
font, and applies the painted field's stateless horizontal-scroll formula for
both host and hostless paths. During shortcut capture the dialog controls are
inert and pointer presses restore focus to the capture control.

## Consequences

Stale clicks cannot cross palette sessions or leak past earlier queued edits,
overlay visibility matches session state after every replay, rapid repeated
toggles and drags keep their exact chronological result, and scrolled clicks
match what the field actually painted.
