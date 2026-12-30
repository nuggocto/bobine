# 0019 · Canvas handoff fidelity and delayed probe focus

- Status: accepted
- Date: 2026-12-29

## Context

Replaying an in-loop browser or palette open cleared the live query-blur
batch flag, so a later Shift+Tab blur could be overwritten and focus would
return to the query field. A delayed interactive probe failure reopened the
browser even when the user had already opened a newer browser session and
moved focus, stealing focus and clobbering the new session state. Palette to
canvas handoff dropped rebound clipboard, Enter, function, and shifted
navigation chords, uppercase Shift+letter fallback was missing from handoff
dispatch, and a canvas handoff command that opened the shortcuts panel or
another modal left trailing navigation on the old handoff destination.

## Decision

The query-blur flag is set and cleared only by live event dispatch and by the
end of the control turn; replay reads it but never clears it. Probe outcomes
check whether a browser overlay is already open before surfacing an
interactive failure: an open newer session keeps its query, entries,
selection, and focus, while a closed browser reopens as before. Field
clipboard and history operations carry their originating key chord, pending
palette activation forwards unbound non-modal keys as raw-key ops, and canvas
handoff dispatches them with a shared uppercase-letter fallback that respects
explicit shifted rebinds. Canvas handoff retargets trailing palette ops when a
command opens shortcuts, browser, or palette.

## Consequences

Explicit focus survives same-batch modal replay, delayed probe failures no
longer steal focus from a newer browser session, rebound chords and default
Shift+letter shortcuts behave identically whether batched or separated by a
repaint, and chained modal opens from canvas handoff keep subsequent
navigation.
