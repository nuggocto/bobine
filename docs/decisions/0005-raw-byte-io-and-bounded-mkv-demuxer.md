# 0005 · Raw-byte local file I/O and bounded streaming MKV demuxer

- Status: accepted
- Date: 2026-12-28

## Context

Bobine opens local media from raw POSIX path bytes, including non-UTF-8 names
and leading-dash names, and rejects anything that is not a regular file.
Pre-checking the path with `stat_os` before opening leaves a race window: a
symlink can be swapped between the check and `open_os`. The Matroska reader
also handles untrusted files and needs hard bounds on nesting, metadata,
packets, and index jumps without calling a native demuxer. Linking
`libavformat` would add native state and a codec-coupled dependency to code
Bobine reads itself.

## Decision

`MediaFile.open` validates the path bytes and calls
`std.sys.Fs.open_os(path, .ReadNonBlock)` directly. Path validation rejects any
leading `<scheme>://` URI (generic RFC 3986 scheme syntax) plus known
schemeless prefixes (`file:`, `pipe:`, `fd:`, `data:`, `urn:`, `mailto:`)
while allowing local names with colons. A single `stat_fd` on the open
descriptor is the regular-file gate. Directories, character devices, block
devices, FIFOs, and symlinks pointing at non-regular files fail with
`NotRegularFile` from that check, whereas Unix domain sockets fail directly at
`open_os` with an `Io` error (Linux `ENXIO`). Symlinks pointing at regular local
files open cleanly. The descriptor length and identity come from that same
`stat_fd`. Path bytes stay in `OsPath`; only `display_path()` converts them for
display.

The MKV reader in `demux/mkv.blood` is pull-based and streaming over
`MediaReader`. It keeps a 64 KiB read-ahead buffer and repositions its `pos`
cursor for indexed jumps, refilling the window at the new cursor; a failed or
empty refill clears the buffer so stale target bytes cannot be read after a
failed seek restores the cursor.
`MkvDemuxer.open` parses the EBML header, rejects `EBMLReadVersion != 1`,
checks the DocType (`matroska` or `webm`), finds the Segment, scans top-level
children until the first Cluster, and follows `SeekHead` entries for `Info`,
`Tracks`, `Cues`, chained `SeekHead` elements, and the lowest-offset `Cluster`.
Every `SeekPosition` is validated against the Segment bounds while parsing
`SeekHead`, including entries for elements that are already parsed or not
followed. Only followed targets stay in the parsed-head table; unrelated IDs
and extra `Cluster` entries are dropped after validation, and the table is the
only copy of kept targets. Sequentially encountered `SeekHead` elements are
stored there, and reachable `SeekHead` references are walked with an explicit
DFS active path and completed set, so shared forward heads are accepted while
true cycles fail with `SeekCycle`. After the DFS, missing metadata targets are
followed from the same table; unparsed targets consume the jump budget. Both
the retained `SeekHead` count and jumps are capped by `max_seek_jumps`, and
out-of-segment positions fail with `OutOfBounds`. `Info`, `Tracks`, and a
non-empty `Cues` are required, so an unindexed file fails instead of triggering
a full-file scan.

`DemuxLimits` caps nesting at 32 levels, metadata at 64 MiB, a packet at
32 MiB, video dimensions at 8192, `SeekHead` nodes and jumps at 16, tracks at
256, and cues at 524,288. Metadata accounting charges parsed container bytes
for `EBML`, `SeekHead`, `Info`, `Tracks`, and `Cues`, and also charges retained
structures such as `CodecPrivate` bytes, track records, `SeekHead` nodes, kept
seek targets, cue entries, and the primary cue index before they are allocated
or kept. Skipped top-level element headers are charged to the metadata budget
as they are scanned during open and during packet iteration, so dense `Void`
or unknown headers cannot bypass the ceiling. Short text metadata (`DocType`, `CodecID`) is capped at 1024 bytes and
rejected before its payload is read; track and cue count ceilings are checked
before parsing an excess entry, and oversized float widths fail before their
payload is read. Unknown sizes are accepted only for `Segment` and `Cluster`;
every other element with an unknown size is rejected with
`UnknownSizeNotAllowed`. Element headers are depth-checked as they are read, so
hostile nesting fails with `NestingLimitExceeded` at the configured depth.

Track parsing maps `V_MPEG4/ISO/AVC` to `H264` and `A_AAC` to `Aac`, rejects
`ContentEncodings` with `EncryptedOrCompressedTrack`, rejects duplicate or
zero track numbers, rejects zero `DefaultDuration`, rejects non-unit
`TrackTimestampScale` and `FlagLacing` values above 1, validates video and
display dimensions, and validates audio sample rates and channel counts.
H.264 tracks require `CodecPrivate`; AAC tracks require both an `Audio` element
and `CodecPrivate`, and any audio track requires an `Audio` element. Opening
requires at least one H.264 video track; audio is optional, but any audio
tracks require at least one AAC track. `Cues` positions are validated against
the Segment bounds, cue track numbers must reference declared tracks, and
cues are sorted by time, cluster position, and track number. Cue relative
positions are measured from the Cluster payload start per RFC 9559: opening
checks them from a minimum 5-byte Cluster header against the Segment bounds,
and `seek_to` checks them against the actual Cluster payload end. Either
failure reports `OutOfBounds`.
Cue track positions with a non-zero `CueCodecState` fail with
`UnsupportedCodecState`. A budgeted index of cues for the primary video track
(falling back to all cues) is built once during open.

`seek_to` binary searches that pre-built cue index directly with no scan or
allocation, using a zero-allocation lookup helper. It clamps targets before
the first cue to that cue, picks the latest cue at or before the target, and
validates that the cue points at a complete `Cluster` header inside the
Segment before resetting block and lacing state; a failed validation restores
the previous read cursor. `next_packet` reads `SimpleBlock` and `BlockGroup`,
validates declared track numbers, reserved flag bits, `FlagLacing`, and
multi-frame lacing with typed `InvalidLacing` / `Truncated` failures, and
rejects `CodecState` inside `BlockGroup` with `UnsupportedCodecState`. Packet timestamps
subtract `CodecDelay` with checked arithmetic; laced frames advance by
`DefaultDuration` when present and otherwise report an undetermined timestamp.
`DiscardPadding` attaches to the first frame when negative and to the last
frame when positive per RFC 9559. Packet bounds are checked before reading a
block body.

The raw-byte CLI path starts at `std.os.args_bytes()` and carries
`--probe-mkv <path>` as raw `OsPath` bytes into `MediaFile`, `MediaReader`,
and the MKV demuxer without UTF-8 conversion. It reads the first packet from
the demuxer's initial cluster cursor before calling `seek_to(0)`, so the first
packet summary and seek target come from separate steps. It prints the
display-safe path, length, identity, container metadata, cues, seek target,
and first packet summary.

## Trade-offs

A pure Blood demuxer costs more code than calling `libavformat`, but keeps
container parsing deterministic, testable through in-memory `MediaReader`
layers, and free of a native library dependency. Requiring `Cues` rejects
unindexed or truncated files that could otherwise be recovered by scanning;
a recovery scan would need its own clearly bounded path. Double-counting
parsed metadata and retained structures makes the metadata budget stricter
than the file size alone, so small malicious files with many tiny elements
hit the ceiling before they can grow memory.
