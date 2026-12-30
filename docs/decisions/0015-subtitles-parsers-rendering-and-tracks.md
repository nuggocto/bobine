# 0015 · Subtitle parsers, rendering and track identity

Accepted 2026-12-30

Bobine reads local UTF-8 SRT, WebVTT and ASS in Blood. The Matroska
reader makes a separate pass for text packets, skips bitmap payloads and
restores the original demux position. This adds work when opening a film
with embedded text. It keeps file access, ASS style lookup and cue sorting
out of playback and lets a replacement probe fail before changing the
current film. Live probes use the OS random source for the secure style
map. Headless tests use a deterministic stream.

Discovery tries three exact same-stem names and accepts one extra path.
Each file and the combined embedded input have an 8 MiB limit. A track
can contain 50,000 cues, each with at most 4,096 bytes and 64 spans.
These conservative limits bound allocation when many small formatted
events expand into separate objects. The embedded scan also charges cue
and span objects against its metadata budget. An explicit file error stops
the open. A bad neighbor or embedded text track produces a warning.

The probe moves the cues into an index sorted by start, end and source ID.
Prefix maximum ends retain earlier overlaps. A separate sorted list of
ends lets a short reply disappear during a held frame even when another
line continues. Both display and the next redraw use the same signed
offset. The renderer measures styled spans, wraps at UTF-8 boundaries and
reserves disjoint rows for both tracks. It can reduce the requested size
when space runs out. At most twelve rows are painted, with fewer on small
windows. Excess text is omitted from the picture and remains indexed.

Each delay uses the film's storage identity plus a track key. Embedded
keys use the Matroska track number. External keys use the BLAKE3 digest of
the supplied path bytes. A renamed file or a different spelling of the
path therefore has a separate offset. The existing storage worker restores
delays for all loaded keys together, so cycling tracks needs no reads.
Private sessions use the same selection logic with an in-memory database.

The host shapes text using installed fonts. Basic ASS emphasis, alignment
and readable foreground colors survive. Unsupported effects are listed in
the report. PGS and VobSub have no decoded text or indexed timings, so
Bobine identifies them in the menu and explains the limitations. This
keeps font installation, bitmap decoding and animated typesetting outside
the player.
