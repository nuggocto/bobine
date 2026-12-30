# 0020 · Chronological focus handoffs and modal key parity

- Status: accepted
- Date: 2026-12-29

## Context

Palette Shift+Tab marked an out-of-band batch flag instead of queuing a
chronological op, so a following Enter could probe a file through the newly
opened or revealed browser before focus moved to Close, or execute a reopened
palette command instead of closing it. Modal shortcut registration accepted
every command-modifier chord, while shortcuts handoff used a command allowlist
with no modifier check, dropping a rebound Ctrl+V toggle and letting a plain
letter rebound to a browser open fire during handoff. Browser file activation
closed the browser and dropped trailing playback keys that arrived before the
next repaint.

## Decision

Shift+Tab queues `.ShiftTab` on the chronological modal queue for pending
palette and browser activations. Replay tracks whether the focused destination
is its Close button, resets that state when a modal opens, refreshes, dismisses,
takes a pointer click, or runs a modal-changing command, ignores typing while
Close is focused, and treats Enter as activating the focused Close button
without probing a file or executing a palette command. The runner then focuses
the topmost overlay's Close button when close focus survived replay. Modal
shortcut registration and shortcuts handoff share one modifier predicate over
`cmd`, `ctrl`, and `opt`. Browser file activation marks a canvas handoff when
no other modal is open, forwards trailing browser ops through shared field-op
key translation and canvas dispatch, and converts remaining browser ops to
palette ops when a handoff command opens a different modal.

## Consequences

Batched and repaint-separated modal interactions close the same destination
with the same focus, typing never leaks into a blurred query after Shift+Tab,
rebound command and non-command chords behave identically in separate turns
and handoff, and playback keys queued after a browser file activation reach
the exposed canvas chronologically.
