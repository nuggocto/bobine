# 0018 · Modifier-preserving canvas handoff and session-locked modal actions

- Status: accepted
- Date: 2026-12-29

## Context

Palette-to-canvas handoff dropped the originating key modifiers, so Alt+Q
quit, rebound Shift+Q did not fire, and Shift+Right lost extension. Replaying
a palette command restored top-overlay focus even after an explicit Shift+Tab
blur, stealing focus from modal Close buttons. Browser, palette, and shortcuts
sessions were renumbered during replay rather than eagerly on open, shortcuts
rows were keyed only by row index, and header or row actions carried no
session id, letting stale releases mutate a replacement session. Browser query
PageUp/PageDown were missing and palette handoff translated page keys as
single-row moves.

## Decision

Field operations carry `ui.Mods` for typed text, caret moves, and deletions,
and palette-to-canvas handoff dispatches those modifiers through the shortcut
map while keeping line moves on Home/End and unit deletes on Backspace/Delete.
Top-overlay focus restoration is skipped whenever the batch query was
explicitly blurred. Every browser, palette, and shortcuts open eagerly
allocates its session id before replay and carries it through the open op, and
replay accepts carried session ids or allocates fresh ones when absent.
Shortcuts list rows include the shortcuts session id, header and row actions
stamp their session id, and handlers reject non-zero mismatches eagerly and
during replay. Browser PageUp/PageDown move by the visible row count in both
direct browsing and palette handoff.

## Consequences

Palette canvas handoff preserves Alt, Shift, and other modifiers instead of
quitting or dropping rebinds, explicit focus survives modal reopen replays,
stale header and row releases cannot affect replacement sessions, and direct
and handoff browser paging select the same row regardless of repaint timing.
