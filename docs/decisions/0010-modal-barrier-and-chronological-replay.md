# 0010 · Modal barrier, chronological replay, and focus handoff

- Status: accepted
- Date: 2026-12-29

## Context

Bobine's file browser, command palette, and keyboard shortcuts dialogs can open,
switch, close, and receive batched host events before a repaint runs. Separate
queues for fields, clipboard actions, and overlay commands let events reorder
across modal transitions: a trailing `q` could quit playback after an unrepainted
switch, a stale pointer click could act on a replacement modal session, or a
`Tab`/`Shift+Tab` could be lost between overlays.

## Decision

- **Single modal barrier and FIFO queue.** One persistent `"overlays"` container
  holds the root input handler whenever any overlay is open, and collapses to
  zero size when closed so it stays out of Tab order. All deferred browser,
  palette, shortcuts, field, clipboard, escape, fullscreen-exit, and queued root
  commands enter one chronological `PlayerModalOp` queue drained in FIFO order
  by `modal_ops.blood`.
- **Session-locked actions and ghost isolation.** Every browser, palette, and
  shortcuts open allocates a monotonic session id. Row keys, header buttons,
  and deferred close/activation messages carry that session id; actions from a
  superseded or covered session are ignored. While a modal switch waits for a
  repaint, only the topmost modal renders interactive controls.
- **Unified handoff target and focus ring.** Replay maintains a single
  `PlayerHandoffTarget` (`None`, `Browser`, `Palette`, `Shortcuts`, `Canvas`)
  and a `PlayerHandoffFocus` ring matching Blood's native focusable containers
  and buttons. Top-level lifecycle ops (`Browser { op: .Refresh { .. } }`,
  `PaletteOpen`, `ShortcutsOpen`, dismissals) execute before handoff
  translation, clear stale handoffs, and retarget trailing ops to whatever
  surface is exposed next.
- **In-loop execution and field fidelity.** Palette commands and queued root
  commands run in place inside the replay loop through `modal_commands.blood`,
  preserving relative speed, volume, and track ordering and toggling mute or
  fullscreen chronologically. Search fields route edits, clicks, pointer drags,
  and clipboard ops through `PlayerFieldOp`, preserving directional selection
  anchors, blur state, and stateless horizontal hit-test scroll.
- **Explicit focus handoff and repeat safety.** `ModalEscape` queues whenever
  modal ops are pending so Escape cancels or dismisses in event order. After
  replay, `modal_runner_step.blood` focuses the resolved target id explicitly.
  Holding Space, Enter, or Escape across modal open/close or shortcut capture
  cancellation swallows OS key repeats.

## Trade-offs

Funneling batched modal input through one replay state machine adds code inside
`pipeline/player/modal_*.blood`, but it eliminates race conditions between
host event batches and repaints and makes multi-modal sequences deterministic
under headless `ui.app.Runner` tests.
