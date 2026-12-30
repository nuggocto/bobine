# 0012 · Single modal barrier and chronological modal queue

- Status: accepted
- Date: 2026-12-29

## Context

Switching between the command palette, shortcuts panel, and file browser
removed the previous modal barrier while the newly opened modal did not block
input, so batched host events could still reach root playback shortcuts.
Separate browser, palette, and clipboard queues also broke cross-modal batch
ordering: copies before a reopen, stacked copies, and copies before an Escape
dismissal were replayed out of order or lost.

## Decision

`"overlays"` is the persistent modal barrier whenever an overlay is open, with
an always-`blocks_input` overlay style and the root input handler attached to
both `"overlays"` and `"player-root"`. Global playback shortcuts are not
registered while any overlay is open. Modal scrims remain non-blocking inside
the barrier, and only the topmost active modal renders interactive controls. A
previously committed modal retains an invisible hit tree only during the
opening batch so frozen pointer routes still resolve across a modal switch,
then disappears after repaint so covered controls never receive keyboard focus.
Eager modal commands only clear live search state when the chronological queue
is empty; replay starts from committed-open snapshots, keeps open flags and
overlay visibility synchronized on every step, and restores focus to the
topmost reopened modal.

Browser and palette deferred operations live in one chronological
`Vec<PlayerModalOp>` queue on `PlayerState`, together with committed-open and
committed-field snapshots. One replay loop in `modal_ops.blood` drains the
queue in FIFO order, runs host-shaped field layout and clipboard callbacks,
handles palette-to-browser handoff in place, preserves clipboard writes before
dismissals, and skips probes or commands cancelled by a later dismissal before
reopening.

## Consequences

Cross-modal and stacked batches keep exact event order, failed probes can
still restore the committed query, and Escape-dismissed copies use the same
host-shaped click hit testing as separate turns. Scrolled field click/copy
results match whether Escape runs in the same batch or a later one.
