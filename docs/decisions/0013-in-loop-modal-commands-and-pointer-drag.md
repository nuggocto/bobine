# 0013 · In-loop modal commands, session activation guards, and pointer drags

- Status: accepted
- Date: 2026-12-29

## Context

Deferring palette command execution until after the modal replay loop
reordered commands behind later field edits, and replaying `.Palette` or
`.PaletteActivateCommand` without checking the live palette session let stale
clicks run after an earlier activation. Palette activation also eagerly closed
the palette before a switch, leaving a gap where a following `q` could reach a
global shortcut or leave `palette.open` out of sync with the overlay stack.
Clicking a stale browser row before an earlier queued `Enter` mutated the
selection out of chronological order. Ghost hit trees for previous modals
still emitted stale button clicks during a switch, and search fields ignored
pointer drag selection.

## Decision

Every palette `CommandId` executes in place inside the modal replay loop at its
chronological position; only effects that need the runner (fullscreen toggle
and quit) are dispatched after the loop, and `.Quit` stops later modal ops.
Activation commands are guarded by the live palette session and close the
palette state and overlay together unless reopening the palette. Palette
activation always queues its command, pre-positions the next overlay/focus
surface before closing the palette, hands trailing palette ops to an exposed
browser beneath the palette, and keeps the browser selection untouched until
queued row activation replays. Ghost modals keep only empty layout containers
and a non-editable route placeholder so frozen pointer routes cannot trigger
stale buttons or edit hidden fields. Search fields emit pointer-drag operations
while pressed, extend selection from the down anchor in both directions, and
clear drag state on release, cancel, dismissal, or modal switch.

## Consequences

Modal batches keep exact event order, stale clicks cannot run after a prior
activation, the palette open flag always matches overlay visibility, stacked
browser queries and clipboard copies survive palette activation, and dragging
across a query selects the intended range including right-to-left suffixes.
