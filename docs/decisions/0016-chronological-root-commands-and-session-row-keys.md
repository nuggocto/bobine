# 0016 · Chronological root commands and session-keyed rows

- Status: accepted
- Date: 2026-12-29

## Context

Field edits reached browser and palette query state eagerly, so earlier queued
operations could filter against a future query. Replay unconditionally
restored top-overlay focus, stealing focus after an explicit Shift+Tab.
Palette and browser rows keyed only by command or path let pointer presses
survive a new modal session. Non-modal root commands mutated playback and view
state ahead of queued palette commands, palette-to-shortcuts activation dropped
trailing navigation, summed volume steps lost boundary saturation order, and
eager wheel scrolling was overwritten by queued field replay.

## Decision

Query fields echo edits immediately but only chronological replay updates
browser and palette query state, restoring committed queries before replay.
Top-overlay focus is restored only when a palette activates or a modal reopens
after an in-batch close or dismissal. Palette rows are keyed by palette session
id and command identity, and browser row keys start with the little-endian
browser session id. Non-modal root commands queue as `RunCommand` and replay
through the shared in-loop command executor, and palette-to-shortcuts
activation hands trailing movement and wheel operations to shortcuts
navigation. Volume steps advance a pending percentage with saturation at each
step, and browser and palette wheel deltas queue on the modal barrier.

## Consequences

Hidden-file toggles and other queued operations use the committed query,
explicit keyboard focus survives opening replay, stale presses cannot cross
modal sessions, mixed root and palette commands keep their chronological
order, palette-to-shortcuts navigation continues in the same batch, volume
saturation matches sequential key presses, and typed queries with wheel input
keep the requested scroll offset.
