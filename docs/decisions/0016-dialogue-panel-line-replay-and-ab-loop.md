# 0016 · Dialogue panel, line replay and A-B repeat

Accepted 2026-12-30

A subtitle can move when the viewer changes its delay. A search can move
the same line to another row. Bobine identifies the selection by track key
and source cue ID. The panel keeps matching indices and draws only the
visible rows. Filtering costs a pass over the track when the query changes.
Ordinary redraws need no search or database access.

Replay and cue loops use the primary track's adjusted times. Each pass
starts at the adjusted start minus the configured lead-in, clamped to
zero. A two-pass loop requests one return seek. Adjusting the delay moves
both boundaries without restarting the count. A-B repeat uses media
positions, so a subtitle correction leaves those points alone.

The playback clock drives these decisions. The player remembers the end
of the previous primary cue because the index drops it at that exact
instant. It handles a due pause or seek before checking for end of film.
The existing seek path replaces the decoder generation and trims audio.
This costs a seek per repeat but keeps buffered samples from the previous
pass out of the next one.

Bookmarks use the existing per-file store. A cue bookmark saves its track
key and cue ID in the label, along with a snapshot of the adjusted time
and plain text. This keeps the marker attached across delay changes. An
edited subtitle file that renumbers cues can invalidate that association.
A time-only mark uses an empty label. The panel applies edits immediately.
The storage worker writes them in order and reports failures. Private
sessions use the same operations on the in-memory database.
