# 0021 · Lifecycle-first modal replay and handoff focus ring

- Status: accepted
- Date: 2026-12-29

## Context

Top-level modal lifecycle ops could be swept into a handoff conversion while
trailing keys arrived in the same batch, discarding a browser refresh and
running later keys on the wrong surface. The handoff focus flag only modeled
query versus Close, so Tab, repeated Shift+Tab, Space activation, command-mod
chords on buttons, and shortcut Rebind focus were dropped. Closing a modal
during replay also cleared its handoff flag without retargeting trailing ops to
the newly exposed surface.

## Decision

Replay handles browser refresh/dismiss and palette/shortcuts open/dismiss
before any handoff dispatch, and every lifecycle transition clears all handoff
flags and focus state. `PlayerHandoffFocus` models the exact browser, palette,
and shortcut focus rings including windowed rows and the initial shortcuts
None state; Tab and Shift+Tab are queued as chronological handoff ops, button
activation accepts Enter or Space, and command-modifier chords still dispatch
to canvas shortcuts while a button is focused. Closing any modal during replay
retargets trailing ops to the remaining palette, browser, or shortcuts surface,
or marks the appropriate source's canvas handoff when no overlay remains. The
runner receives one resolved `FocusNode` target when replay explicitly moved
focus, including shortcut capture; otherwise existing focus-restoration
fallbacks remain in charge.

## Consequences

Batched and repaint-separated modal interactions preserve lifecycle ordering,
never leak trailing keys onto a stale surface, and focus the same target
widget after replay as native UI traversal would.
