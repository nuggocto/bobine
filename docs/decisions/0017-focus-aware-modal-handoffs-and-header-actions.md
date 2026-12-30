# 0017 · Focus-aware modal handoffs and header actions

- Status: accepted
- Date: 2026-12-29

## Context

Reopening a modal or entering a browser directory restored query focus even
when the user had just moved focus with Shift+Tab. A palette activation that
exposed the player canvas dropped trailing keys queued while the palette query
had focus. Opening a browser over an active palette reused the explicit
dismissal path and cancelled an earlier palette command. Static header button
ids let presses survive session replacement, and palette query navigation did
not forward page keys into shortcuts or browser handoffs.

## Decision

A per-turn query-blur flag suppresses reopened-modal and directory-entry focus
restoration after an explicit field blur. Modal dismissals carry whether they
cancel pending activation; modal replacements close with `cancels_pending`
false. Palette activation that exposes the canvas marks a canvas handoff and
translates trailing palette ops back into canvas key dispatch through the
shortcut map. Browser, palette, and shortcuts header actions are wrapped in
session-keyed rows, shortcuts gain its own session counter, and palette query
page keys queue as palette page ops forwarded through shortcuts and browser
handoffs.

## Consequences

Explicit keyboard focus survives modal reopen replay, trailing playback keys
after palette activation execute chronologically on the canvas, replacing a
palette with a browser preserves the earlier palette command, stale header
presses cancel across session changes, and page keys continue working after
palette-to-shortcuts handoff.
