# Unified modal handoff target and native focus parity

## Decision

Modal replay tracks a single `PlayerHandoffTarget` (`None`, `Browser`,
`Palette`, `Shortcuts`, or `Canvas`) and a `PlayerHandoffFocus` ring that
includes every focusable container Blood paints (`overlays`, `browser-list`,
`palette-list`, `shortcuts-list`) alongside buttons and rows.

Query fields capture Tab and Shift+Tab whenever modal operations are pending,
not only when an activation is pending. Tab capture also runs from modal
containers while work is queued so focus changes never bypass chronological
replay. Modified keys queue as `RawKey` ops even when they match a registered
modal shortcut, allowing replay to either feed them directly to active shortcut
capture or dispatch them through the normal canvas/modal shortcut path.

## Why

A single destination replaces separate palette and browser handoff flags that
could disagree after chained modal switches, which dropped trailing commands
such as fullscreen after `Browser -> Palette -> Canvas`. Modeling focusable
containers matches Blood's real Tab order one-for-one, so focused rows and
buttons agree with native focus after same-batch edits and repaints. Capturing
registered chords while activation is pending prevents native dialog shortcuts
from firing eagerly before replay reaches shortcut capture. Treating plain or
unshifted activation predicates separately keeps Shift+Space from pressing
focused buttons.
