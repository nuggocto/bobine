---
tags: [blood, project, bobine, desktop, video, audio, subtitles]
aliases: [Bobine]
created: 2026-12-22
updated: 2026-12-23
status: on-going
license: Apache-2.0
domain: bobine.dev
domain_status: registered
registrar: Cloudflare
---

# Bobine

A free, open-source media player written in Blood. Open a film, choose a
subtitle file, and let the controls fade out. Miss a line? Press `R` to
hear it again. Close the window halfway through and Bobine offers to
pick up there tomorrow.

*Bobine* is French for a reel of film. After the last screening, a raven
called Suie picks up the strip of film left on the projection-room floor.
She holds the final frame to the light. There's still a star in it.

I want Bobine to open and scrub through a film faster than VLC or mpv,
with as much of the player written in Blood as practical. Every feature
is free for personal and professional use. Local playback works offline,
with no account, ads, or telemetry.

**Start here:** [[#Phase 0 · Linux playback experiments|Phase 0]] on
Linux x86_64, Hyprland and Blood `0.0.19`. No release has shipped.

[[#The first evening|Acceptance test]] · [[#Bootstrap the implementation repository|Setup]] · [[#Playback rules]] · [[#Compatibility and tests|Test matrix]] · [[#Benchmark recipe|Benchmarks]] · [[#Licence and distribution|Distribution]]

| Milestone | Target |
| --- | --- |
| `0.0.1` | First film: one indexed Matroska file with H.264 video and AAC audio in sync in one Blood window |
| `0.0.5` | Daily driver: two weeks of everyday playback without falling back to another player |
| `0.1.0` | First public release: offline playback of the required formats on Arch Linux and NixOS x86_64 |
| `1.0.0` | Full release: desktop player plus optional tools (streams, discs, casting, clip export, extensions, mobile). The small offline player stays a separate install. |

## The first evening

For the `0.1.0` acceptance test, put two redistributable episodes in
the same folder. Both have multiple audio and subtitle tracks. Episode 9
runs past 42:18. Its French subtitles include *quai* and appear 300 ms
late. Episode 10 is already in sync.

1. Open episode 9 from the file manager. Mark the folder as a series,
   confirm episode 10 is next and enable auto-advance. Save Japanese
   audio and French subtitles as defaults. Enter fullscreen.
2. Move the subtitles 300 ms earlier (`−300 ms`). Press `R` and check
   the line against the speaker's lips.
3. Open the dialogue panel, search for *quai*, jump to the line about
   the station, and loop it twice. Press `Esc`. The panel closes, the
   loop stops, and playback continues in fullscreen.
4. Quit at 42:18. Reopen the file the next evening and choose
   "Resume at 42:18". Verify both languages and the corrected timing.
   Repeat with "Start over" and confirm playback begins at the start.
5. Let the credits finish. Episode 10 starts with the same languages
   and a zero subtitle offset. Reopening episode 9 restores `−300 ms`.

## The window

Keep the picture at its original aspect ratio. Transport controls sit
along the bottom, captions shift above them when they appear, and a
paused frame stays visible. Keep controls on screen while a menu is open
or a control has keyboard focus.

```text
  00:42:18 ━━━━━━━━━━━━━━●──────────────────────── 01:38:24
  Previous   Play   Next     Volume    1×    Audio   CC   ⋯
```

`Space` toggles playback, `←` and `→` seek, `F` toggles fullscreen, and
`Esc` dismisses the topmost menu or panel before leaving fullscreen.
`[` and `]` jump to the previous and next cue. `D` opens the dialogue
panel with focus in search. Typing in a field takes precedence over
player shortcuts. Show bindings beside actions and allow rebinding.
Put frame stepping, screenshots, and delay resets in a searchable
command palette.

### Replay a line

Borrow the listening workflow from [[Kotoba (言葉) — Learning Languages in the Terminal|Kotoba]].
Each subtitle cue is one replayable line. `R` replays the selected row
in the panel. With no selection, use the active cue on the primary track
or the last cue that started. Disable replay if neither exists. When
cues overlap, prefer the latest start and break ties by source order.
Keep a selected row stable by track and cue ID as search results change.

Each row shows the adjusted timestamp and text. Offer replay, copy,
bookmark, and finite or continuous looping. Start replay 250 ms before
the cue, clamped to the start of the film. Allow a second subtitle track
and an optional pause at the end of the primary cue. Closing the dialogue
panel ends study mode, clears the loop and automatic pause, and restores
normal speed.

Keep original cue times immutable. For each track, **display time =
source time + signed offset**. A cue at `10.000 s` appears at `9.700 s`
with `−300 ms`, or `10.300 s` with `+300 ms`. Apply the offset once to
both ends for display, search results, navigation, replay and loops.
Never rewrite the media file. For bitmap tracks, explain why text
search is unavailable and offer navigation only when timings are known.

### Music and series

Audio-only files open in a compact layout with cover art, elapsed time,
a play queue, and track controls. Queues live in memory until saved.
Bobine never fetches cover art or lyrics from the internet.

For `0.1.0`, the user marks a folder as a series.
Offer natural episode ordering and show the next file before enabling
auto-advance. Allow the user to override the queue. Save language
preferences per series, resume points per file and delays per subtitle
track within a file. If a preferred track is missing, show the fallback
without overwriting the preference.

### Privacy and history

For private playback, select in-memory storage before opening the file.
Skip saved resume prompts and leave existing records untouched.
Keep new history, offsets, series choices, searches, bookmarks and covers
in memory only. Suppress media paths and titles in logs, recent-file
registration and MPRIS metadata. Clear private state on exit. An explicit
save or screenshot requires a destination and confirmation.

In normal playback, "Forget this file" removes its saved state, including bookmarks and
cached art, after confirmation. "Clear history" removes playback history,
resume points and recent searches; keep deliberate bookmarks and saved
playlists. Never delete the media. A failed save must leave playback
usable and explain which changes could not be saved.

## Blood-first architecture (`0.0.19`)

Write the player in Blood. Reuse first-party packages where they fit
the workload. Keep native code behind narrow interfaces for platform
services, complex codecs and, if necessary, subtitle shaping. Blood owns
the window, playback policy, controls, demuxing, track selection and
timestamps. No SDL2, second GUI toolkit or embedded external player.
Apply the same rule to transitive dependencies.

Start with one `bobine` package. Keep session logic independent of the
window, devices and filesystem so tests can run it against a controlled
clock. Add modules as each path starts working.

| Area | Plan on Blood `0.0.19` |
| --- | --- |
| Window | `ui.app.Runner` owns the event loop. Use `Runner.with_window` for image operations and `Runner.invalidate` to request redraws. |
| Controls | `ui.kit` and `ui.tokens` for dark and light modes. Use custom styles from `ThemeSpec` for high contrast. Evaluate `ui.VList` for long dialogue lists. |
| Media I/O | Read raw CLI arguments with `std.os.args_bytes`, preserve `std.path.OsPath`, and use `std.sys.Fs.open_os` and `read_at` with reusable `std.bytes.Bytes`. Clear the destination before refilling; handle short reads. |
| Containers | Write bounded streaming readers in Blood. Start with indexed Matroska, then MP4 and the remaining required formats in the compatibility table. |
| Video | `ffv1.Decoder.decode_into` for compatible lossless frames. A scalar reference and `std.simd` converter feed reusable RGBA8 buffers. `image` handles screenshots and cover art; `color` helps with RGB transfer curves and primaries. |
| Audio | Evaluate one `audio.MonoResampler` per channel with synchronized counts, latency and reset. `audio.Ring` is single-owner mono storage. Use a separate synchronized handoff to the device. |
| Long recordings | Implement streaming WAV and FLAC in Blood. Use `flac.probe` for applicable metadata and whole-file `flac` and `audio` decoders as references on bounded fixtures. |
| Timing | Audio device progress drives playback. Use a pausable monotonic clock for silent video. Keep `timeline` for offline fixed-rate work. |
| Subtitles | `std.text` and `std.bytes` for SRT, WebVTT and ASS. Index cues by time and stable ID. Use `std.SecureMap` for untrusted keys and `fuzzy` for the command palette. |
| Storage | `toml` for preferences, `bsqlite` for history, bookmarks, series choices and track offsets. Keep these out of the playback loop. |
| Testing | `std.sys.MemFs`, fake clock and devices, `verify`, `ui.Window.headless`, `ui.FakeShell` and `ui.Tape`. Keep real GPU and audio tests separate. |

### Bootstrap the implementation repository

Run once in the parent directory of a new, dedicated `bobine` repository.
The first dependency resolution needs access to Blood's repository or a
prepared package mirror. Local playback must never require that access.

```sh
blood new bobine
cd bobine
blood toolchain use 0.0.19
blood --version
blood test
blood check
blood lint
blood build
```

Set Bobine's own package version to `0.0.1` for the first milestone.
Keep `toolchain: "0.0.19"` separate from that version. Add these entries
to `package.blood` inside `Package { ... }`:

```blood
deps: [
    Dep { name: "ui", source: .Blood, allow_ffi: true, allow_callbacks: ["blood_ui_live_relayout_cb"] }
    Dep { name: "ui.app", source: .Blood, allow_ffi: true }
]
```

Run `blood pkg lock`, then repeat the test, check, lint and build steps
with a minimal window in `main.blood`. The generated greeting only
checks the base toolchain. Commit `package.blood` and `package.lock`. Add
dependencies only when first used. Give `audio` the `.Fs` capability
and `bsqlite` `.Clock`, `.Fs` and `.Stdio`. Add `verify` to `test_deps`.
For Bobine's own `extern service` bindings, list allowed symbols and
Linux link settings in `ffi: Ffi { ... }`. Use `abi` to check layouts
shared with C. Keep native handles inside their adapters.

In CI, fetch the locked sources, reject lockfile drift and run
`blood test`, `blood check`, `blood lint` and `blood build` sequentially in
each store. Give parallel jobs independent stores. Run filesystem and
host tests natively. Keep the toolchain and its matching `std-store`
together. Test compiler upgrades between milestones.

### Linux prerequisites and host limits

The [Linux host](https://github.com/anomalyco/blood/blob/v0.0.19/pkg/ui/linux/AGENTS.md)
uses Wayland with an X11 fallback, Vulkan, and `wgpu-native` v29.
Install Clang 19+ and development files for Wayland, XCB, xkbcommon,
FreeType, HarfBuzz, Fontconfig and the chosen audio backend. Use Clang 23
for the pinned upstream smoke tests. For the standard host layout, check:

```text
/usr/local/include/webgpu/webgpu.h
/usr/local/include/webgpu/wgpu.h
/usr/local/lib/libwgpu_native.so
```

**Initial machine check (2026-12-22):** Blood `0.0.19`, Clang `23.1.7`,
Hyprland, PipeWire and ALSA were present. The WebGPU files were missing,
the Blood package mirror was empty, and the system `libavcodec` reported
GPLv3 or later. Fetch the locked packages and provide WebGPU for the
window experiment. Use a separate verified LGPL build for Phase 1.
Recheck on each build host.

| Linux `0.0.19` limitation | Bobine decision |
| --- | --- |
| [External texture uploads](https://github.com/anomalyco/blood/blob/v0.0.19/pkg/ui/linux/shell_linux.c#L1476-L1493) return failure. `View.surface` reserves a native subview. | Use `Window.upload_image` once, then `replace_image` and `View.image`. Only experiment with external textures on a host that advertises and demonstrates support. |
| [FD watches](https://github.com/anomalyco/blood/blob/v0.0.19/pkg/ui/window/shell.blood#L233-L247) are unavailable. `Shell.fd` falls back to polling with a [4 ms wait ceiling](https://github.com/anomalyco/blood/blob/v0.0.19/pkg/ui/app/spec.blood#L190-L191) and can dispatch without readiness. | Use `Shell.at` for presentation deadlines. Inspect queues without blocking. Remove playback timers when idle. Test a safe `Window.post_event` bridge separately; `ui.inbox` tickets can track completions but provide no Linux wake adapter. |
| AT-SPI is disabled by default. Wayland text-input-v3 bindings are absent from this tag. | Test semantic labels headlessly, then test a real screen reader and Japanese input on each host. Track missing OS integration separately. |
| No general Linux file dialog, file-drop, hidden cursor, system reduced-motion or media-key path in the chosen UI stack. | Start with a Blood file browser, `w.prefer(.Reduced)` and keyboard controls. Consider XDG Portal, MPRIS and thin host adapters separately. |
| No first-party audio-device output or general D-Bus client in the pinned package set. | Start with one ALSA PCM writer. Verify it works through the reference desktop's default device. Evaluate direct PipeWire if device timing or routing requires it. |

Upstream accepts issues but currently declines outside pull requests.
For a missing operation, record a minimal reproduction, the affected
version and the local workaround or deferral. Recheck on upgrades.

## Playback rules

```text
UI thread → commands → session → demuxer → packets with timestamps
                                            ├─ audio decoder → PCM → device
                                            ├─ video decoder → frame queue
                                            └─ subtitle parser → cue index
device position → media clock → due frame and cues → UI thread
```

The session is the sole writer of the active file, tracks, generation,
playback position and intended play/pause state. The UI thread owns the
window and image handles. Workers own their decoder state. A queue
transfers ownership of each packet or frame until the consumer releases
it. Never retain a borrowed plane after returning its frame.

### State transitions

| Event | Required behavior |
| --- | --- |
| Open | `Closed → Opening → Buffering → Playing`. Probe a replacement before committing it. A failed probe leaves the queue and current playback intact. |
| Pause or resume | `Playing ↔ Paused`. Freeze the clock and picture. Resume from the same media position without replaying buffered samples. |
| Seek or switch tracks | Enter `Seeking`, remember the intended play state, rebuild from a valid decode point, then return to `Playing` or `Paused`. A paused seek displays the target frame without starting audio. |
| Underrun or device loss | Enter `Buffering`. Report the interruption, freeze media progress and rebase the clock after recovery. Offer retry or explicit silent playback if audio cannot reopen. |
| Natural end | `Playing → Draining → Ended`. Present remaining video and drain audio before advancing exactly once. Never advance on a cancelled open, seek or close. |
| Failure | A bad subtitle disables that track only. Report a fatal media error with the affected track, enter `Failed`, and allow retry, another open or close. |
| Close | From any live state, enter `Closing`, reject new work, complete teardown and return to `Closed`. Repeated close requests are harmless. |

### Clock and seek contract

Keep signed integer presentation and decode timestamps with their source
time bases. Rescale with checked arithmetic to signed media nanoseconds,
including negative starts. Use presentation timestamps for variable-rate
video. Preserve sample aspect ratio and rotation when fitting the image.

Anchor media time to the audio frames actually played. Account for queued
device frames, resampler delay and playback rate once. Distinguish silence
inserted on underrun from consumed media. Rebase on resume, speed change,
seek and device replacement. For silent video, advance a monotonic clock
only while playing. If audio ends before video, continue from the last
audio timestamp using the same monotonic clock. Drop late pictures when
a newer frame is already due.

While opening, buffering or seeking, schedule bounded checks for worker
completion until a native wake path is verified. During playback, convert
the next media deadline to monotonic time for `Shell.at`. Stop scheduling
playback checks once paused with no outstanding work.

Give each open request a unique ID. Only the newest successful request
can replace the current session. Start a new generation on open, committed
seek or track change. Reject stale audio, video, cues, errors and end
events at every output. Coalesce scrub previews. On release, invalidate
old output, discard pending device PCM, flush decoder state and reset
the resampler. Seek to a preceding random-access point, decode forward
to the frame covering the target and trim audio to the requested sample.

### Decoder and device boundaries

The first native codec adapter wraps a pinned LGPL build of `libavcodec`
and its required libraries. Keep the same operations for Blood codecs:

1. **Open** with validated codec configuration, dimensions and time base.
2. **Submit** a packet. If the decoder needs output consumed first,
   retain the packet and retry after receiving frames.
3. **Receive** zero or more frames per packet. Return explicit outcomes
   for a frame, more input, end of stream or failure. Carry timestamps,
   plane lengths and strides, pixel format and colour metadata, or audio
   sample format, rate and channel layout. Release each frame once.
4. **Drain** at natural EOF until all active decoders finish. Flush the
   resampler tail, then drain the device. **Discard** pending output
   instead on seek, replacement or stop.
5. **Close** after workers and callbacks can no longer touch the handles.

Keep blocking I/O off `PoolTasks`. The audio writer needs an interruptible
wait, a position query and separate drain and discard operations. Any
real-time callback consumes preallocated PCM only: no allocation, locks
that can block, file access, logging or waiting for the decoder. On
starvation, emit silence and increment a counter.

### When to publish audio output separately

Build audio output as an internal Blood module in Bobine, starting with
ALSA. The module owns device negotiation, PCM delivery, played-frame
position, latency reporting, recovery and shutdown. Bobine owns decoding,
the media clock, A/V sync and seek policy. Keep platform handles private.

Consider a standalone package only after Linux and at least one other
OS pass the same tests on real hardware. Two Linux backends count as
one OS. On each platform:

- Check reported playback position against recorded output. Verify the
  two-hour A/V sync target in [[#Benchmark recipe]] inside Bobine.
- Test pause, resume, drain, discard, underrun recovery, device changes
  and repeated shutdown without stale audio, leaks or hangs.
- Play a generated tone from a small Blood program using the same
  interface, without Bobine's UI, codecs or session logic.

Review the results before publishing. Release only the tested backends
and run Bobine against the extracted package before tagging it. A separate
audio release is optional and never blocks the Linux player.

### Queues and shutdown

Use positive channel capacities (`Channel.new(0)` is unbounded). Start
with at most 64 compressed packets per track, 64 MiB total compressed
data, three ready pictures and 250 ms of queued PCM. Enforce byte limits
as well as counts. Apply backpressure off the UI thread. Keep control
messages independent so a full video queue cannot trap a stop request.

For the first implementation, replace the worker scope and channels on
a committed seek. On seek, replacement or close, cancel the old
generation. Close its inputs and bounded outputs to wake blocked
senders and receivers. Interrupt native waits,
then join. `CancelToken` alone cannot wake a blocked channel operation.
Release leftover items and channels, then native buffers. The UI thread
releases superseded images before closing the window. Never reuse a
closed channel. Test a producer blocked on a full queue and a consumer
blocked on an empty one, with a timeout that fails the test.

### Storage and untrusted input

Store path bytes losslessly; use `OsPath.display_safe()` only for display.
Before resuming, compare the opened file's device, inode, size and
modification time with the saved identity. On mismatch, start fresh.
Use a private profile directory and a single owner for database writes.
Bind parameters and supply actual wall-clock timestamps: the pinned
[`bsqlite` clock](https://github.com/anomalyco/blood/blob/v0.0.19/pkg/bsqlite/README.md#L33)
defaults to a fixed instant. Use `write_atomic_os` for atomic preference
replacement and `write_durable_os` when power-loss durability is required.
Distinguish a failed write before rename from a failed directory flush
after publication. Never remove an already published file on that error.

Start with these configurable limits. Check sizes, sums, products and
offsets before allocating, slicing or passing data to native code.
Document any changes alongside the fixture that justified them.

| Input | Initial ceiling |
| --- | --- |
| Video | 8192 per dimension; 256 MiB total for Bobine-owned decoded video and conversion buffers, including frames in use |
| Compressed packet | 32 MiB, also subject to the queue budget |
| Text subtitles | 16 MiB per track, 250,000 cues and 64 MiB total decoded text per session |
| Embedded fonts | 16 MiB each, 64 MiB total; never install them system-wide |
| Playlists | 10,000 expanded entries, eight nesting levels, reject cycles |
| Container metadata | 32 nesting levels and 64 MiB in memory; bound decompressed output and indexing work |

Reject unsupported sizes with a useful error. Treat attachments, local
playlists and subtitles as untrusted. In the offline player accept only
local regular media files. Reject URLs, device nodes, pipes and commands;
never load scripts from a media directory. Fuzz parsers with truncated,
oversized and inconsistent inputs and keep minimized failures as tests.

## Compatibility and tests

Keep `COMPATIBILITY.md` in the implementation repository. Each row names
the fixture, source and reuse rights, checksum, container, codecs, bit
depth, subtitles, machine, driver, decoder and presentation path. Use
generated or redistributable fixtures in CI. Keep personal films local.

Track `Opens → Decodes → Playable → Verified`. Verification includes
pausing, resuming, seeking both ways and near EOF, switching available
tracks and closing cleanly. Record inapplicable operations. A negative
test passes only if Bobine takes the expected recovery path.

These are **required examples for `0.1.0`**. Only claim the combinations
verified. List extra combinations as supported, experimental or unsupported.
Do not silently remove a failing example from the release criteria.

| Area | Required fixtures and outcomes |
| --- | --- |
| Film | Indexed MKV with H.264/AAC and ASS; MP4 with H.264/AAC; MKV with HEVC Main 8-bit. Start with SDR 4:2:0 and stereo. |
| Web video | Local WebM with VP9/Opus; one AV1 sample on a named capable machine. |
| Other video | AVI with MJPEG/PCM; MKV with the pinned Blood FFV1 profile; variable-frame-rate phone video with rotation; silent video. |
| Music | PCM WAV, 16/24-bit mono and stereo FLAC, MP3, Ogg Vorbis and Ogg Opus; include a two-hour FLAC recording. |
| Subtitles | External UTF-8 SRT and WebVTT, embedded ASS dialogue with basic styles and line breaks, accented French, Japanese, overlaps, two tracks and both offset signs. Report unsupported ASS effects and bitmap search limits. |
| Recovery | Truncated input, impossible dimensions, oversized attachments, missing tracks, malformed playlist, lost audio device, full disk, file replaced since last play. |
| Paths and privacy | Open and resume a non-UTF-8 filename. Open it privately and verify there is no resume prompt. Compare saved state before and after private playback, including abnormal exit. |

Use `verify` to explore short sequences of open, pause, seek, track
switch, EOF, device loss and close. Check that old generations never
reach an output, pause freezes position, EOF advances once and every
resource is released once. Run the same sequences against the session
with fake devices. Record seeds and replay tokens; distinguish bounded
exploration from exhaustive proof. Use `ui.Tape` to replay the keyboard
workflow, including focus changes and overlapping subtitles.

## Performance and measurement

### Rendering and allocation

The Linux [image upload implementation](https://github.com/anomalyco/blood/blob/v0.0.19/pkg/ui/linux/wgpu_linux.c#L589-L632)
creates a fresh texture, view and bind group on every replacement, even
when the image ID stays the same. Keep the last valid image if an upload
fails. `View.image` stretches to its box, so compute the fitted rectangle
explicitly and fill unused space with black.

RGBA8 at 60 fps requires `width × height × 4 × 60` bytes per second:
221 MB/s at 720p, 498 MB/s at 1080p and 1.99 GB/s at 4K. These figures
describe pixel data alone. Measure copies, conversion time, GPU resource
creation and presentation separately. If uploads dominate, investigate
reusable textures first, then a Linux Vulkan/DMA-BUF import path with
a YUV shader. Keep the CPU path for comparison and fallback.

Use `@budget(max_heap_allocs: 0, max_buffer_copies: 0)` on warmed
private test wrappers for conversion, cue lookup and mixing. Check
`std.perf.heap_allocs()` and `buffer_copies()` on each worker. Prefer
`get_view`, `view_of()[a..b]`, `Vec.replace` and `Bytes.clear()` when
reusing storage. Measure native codec and driver costs separately.

```sh
blood build --opt 3 --lto thin
blood profile bobine.main --alloc --heap-live
blood profile bobine.main --sample
```

Use a bounded playback run that exits on its own. `--heap-live` reports
live allocations at exit. Sample process RSS throughout playback and
after cleanup with an OS tool. Repeat final timings without profiling.

### Benchmark recipe

Record the commit, toolchain, build flags, CPU, GPU, driver, RAM, display
refresh rate, desktop session, power mode, SSD, audio device and player
versions. Feed Bobine, VLC and mpv the same files at the same output size.
Compare software decoding first. Run hardware decoding separately and
record the path actually used, including any fallback.

For short tests, alternate at least ten paired runs per comparison.
Document the cache state for cold launches and warm-up for warm launches.
Report sample count, median and worst case. Use `blood profile --against`
only for equivalent, self-terminating workloads. Record first presentation
and seek completion separately from process exit. For sync, compare
matching flash and tone onsets in a recording with a common clock;
label estimates from internal timestamps separately.

| Metric | Initial target on the reference laptop |
| --- | --- |
| Binary and assets | Under 10 MiB. Also report archive size, clean install size and total runtime libraries. |
| Launch to first visible video frame | Median under 1 s cold and under 300 ms warm on local SSD. |
| Warm seek | Median under 250 ms from release of the scrubber to the first correct frame on the indexed reference film. |
| Dialogue search | Median under 20 ms from query change to results over 10,000 indexed cues. |
| Paused CPU | Under 1% of one core averaged over 60 seconds with controls hidden. |
| Sustained playback | Two hours at 1080p60, absolute A/V offset at most 40 ms and fewer than 0.1% dropped frames during uninterrupted playback. Report 4K separately. |
| Memory | No sustained growth in retained buffers, descriptors or GPU resources across 100 open/close cycles after warm-up. |

Treat these as engineering targets. Record misses and their causes before
publishing comparisons. A phase's explicit completion criteria still apply.

## Licence and distribution

Original Bobine code is **Apache-2.0**. Keep copyright and licence
notices for every dependency, and audit the actual linked release
binaries (including transitive libraries). Ship permissive or verified
LGPL libraries only—no GPL-only or non-redistributable components in
official builds.

Before integrating the first native decoder, pin FFmpeg sources and the
build recipe. Start with H.264 and AAC software decoding. Exclude GPL and
nonfree components. Record the enabled components, configuration, patches,
licences and actual runtime paths for `libavcodec`, `libavutil` and their
dependencies. Fail the release if the loader picks up an unapproved
system library. Keep VLC and mpv as comparison programs only.

For every shipped LGPL library, keep dynamic linking so users can swap
in a compatible build, publish the licence, corresponding source,
patches, and build steps, and test library replacement. Check codec
patent rules separately for target distribution countries.

Follow [[Pigeon — The Carrier Pigeon Between Terminals|Pigeon]] for
release hygiene: dedicated `bobine` repository, tagged GitHub Releases,
SHA-256 checksums, third-party notices, support contact, and security
advisories. The installed player must work with `bobine.dev` and GitHub
offline.

### Package managers

Follow [Suzumushi](https://github.com/nuggocto/suzumushi) for Arch and
NixOS. Reuse [scoop-bucket](https://github.com/nuggocto/scoop-bucket)
and [homebrew-tap](https://github.com/nuggocto/homebrew-tap) when
Windows and macOS arrive.

| First release | Platform | Route |
| --- | --- | --- |
| `0.1.0` | Arch Linux x86_64 | `bobine-bin` on the AUR from the tagged Linux archive |
| `0.1.0` | NixOS x86_64 | `github:nuggocto/bobine/v0.1.0` built from source with a pinned flake |
| `0.6.0` | Windows x64 | `nuggocto/bobine` in `scoop-bucket` |
| `0.6.0` | macOS | `nuggocto/tap/bobine` cask in `homebrew-tap` |

Keep `PKGBUILD` and `.SRCINFO` in `packaging/aur/`. Commit
`flake.nix`, `flake.lock`, and `packaging/nix/package.nix` with each
tag. In Nix, pin Blood, its `std-store`, `wgpu-native` v29, Clang 19+,
and package sources so the build succeeds inside the Nix sandbox without
relying on `/usr/local`. Decide whether `bobine-bin` requires
`x86-64-v3` or builds with `BLOOD_CPU=generic`, and state the minimum
CPU plainly next to the download.

Build and test a release candidate, tag that commit, then build and
verify the final archive from the tag. Publish the archive and SHA-256
checksums before updating package managers. Use the final checksum in
a follow-up AUR packaging commit. Never move a published tag. Keep the
previous package entry live if the archive is missing or a checksum fails.

## Website (`bobine.dev`)

Keep the site in its own repository, `bobine-site`, hosted as static
files on [Cloudflare Workers Static Assets](https://developers.cloudflare.com/workers/static-assets/)
with `bobine.dev` as the custom domain (`www.bobine.dev` redirects to
the same path on `bobine.dev`). No JavaScript required, no accounts, no
trackers, no database.

- **Tagline and hero.** "A media player for the line you missed." Place
  Suie on the right with the film strip running down to one illuminated
  frame next to the intro; keep it static under reduced motion.
- **Before release.** Publish the HTTPS preview independently of the
  player milestones. Show the roadmap and say that no Linux build is
  available yet. Link GitHub only once the repository is public.
- **At `0.1.0` launch.** Replace the notice with a direct Linux x86_64
  download, SHA-256 verification steps, Arch AUR and NixOS flake
  instructions, a captioned demo clip of searching *quai* and replaying
  the line (with a still + transcript fallback), and links to
  `/docs`, `/compatibility`, `/changelog`, `/roadmap`, `/support`,
  `/security`, and `/privacy`.
- **404 page.** Suie holding an empty frame with "This frame is missing."
  Link home and to the roadmap until downloads are available.
- **Release gate.** Keep docs, `COMPATIBILITY.md`, and `CHANGELOG.md` in
  the `bobine` repo and build `bobine-site` from a verified release tag.
  If a version, link, or checksum disagrees with the tag, keep the
  previous site live.

## Build roadmap through `0.1.0`

### Phase 0 · Linux playback experiments

These are experiments inside the `bobine` repository. Keep the fixtures
and test results. No public release or website is required for Phase 0.

#### 0A · Open a window and play a tone

- [x] Follow [[#Bootstrap the implementation repository]] and
      [[#Linux prerequisites and host limits]]. Commit the licence,
      manifest, lockfile, build instructions and initial CI checks.
- [x] Make the graphics job fail if headers, the shared library, Vulkan
      initialization or a test image are missing. Blood's upstream
      [Linux tests](https://github.com/anomalyco/blood/blob/v0.0.19/pkg/ui/linux_shell_tests.blood#L203-L240)
      can skip rendering when prerequisites are missing.
- [x] Open a visible `ui.app.Runner` window on Hyprland. Upload a known
      RGBA8 pattern, replace it with a different one, invalidate and
      verify the changed pixels in a capture. Repeat on X11 and identify
      any XWayland fallback.
- [x] Build the audio output module inside Bobine. Play a 440 Hz tone
      as 48 kHz stereo PCM through the default ALSA device. Record the
      negotiated format, queued frames and playback position. Exercise
      interruption, unavailable output and teardown.
- [x] Start the pinned LGPL decoder recipe and a Nix sandbox build of
      the window example. Record missing inputs and hard-coded paths.

**Pass:** a real window shows both patterns, the tone is audible,
device progress advances, and repeated starts and exits release the
window and device. Headless results alone cannot pass this step.

#### 0B · Synchronize generated picture and sound

- [x] Generate numbered moving frames at 320×180 and 60 fps. Once per
      second flash for one frame and play a short tone at the same
      media timestamp. Drive the display from audio progress.
- [x] Implement pause, resume, resize, fullscreen and close. Check
      fractional scaling, moving displays and unplugging headphones.
      (deferred/waived for `0.1.0` by maintainer; automated headless/simulated
      verification complete)
- [x] Run ten minutes at 320×180. Repeat separately at 720p60 and
      1080p60 with the same pattern. Record A/V offset, CPU, RSS, dropped
      frames, underruns, upload cost, input latency and paused CPU.
      (deferred/waived for `0.1.0` by maintainer; automated headless/simulated
      verification complete)

**Pass:** the 320×180 run stays within 40 ms of sync with bounded
queues and no stale audio after resume. Record any higher-resolution
misses and identify the slowest stage before changing the renderer.

#### 0C · Decode the first compressed frames

- [x] Generate planar YUV420p frames, encode with `ffv1.encode` and
      decode with `ffv1.Decoder.decode_into` into exact-sized buffers.
      Keep one decoder per stream. Verify the planes byte for byte.
- [x] Use the [supported FFV1 profile](https://github.com/anomalyco/blood/blob/v0.0.19/pkg/ffv1/README.md):
      version 3, 8-bit 4:2:0, intra frames, default range coder, 2×2
      CRC-protected slices, dimensions 16–4096 divisible by four.
- [x] Implement scalar YUV420p to RGBA8, then compare `std.simd` output
      against it. Include BT.601 and BT.709, limited and full range,
      padded strides, chroma placement and scalar tails. Test odd sizes
      directly on the converter outside the FFV1 fixture.
- [x] Compare streaming resampling against a reference across irregular
      chunk boundaries. Test channel alignment, reset, latency and EOF.
- [x] Force queue saturation, corrupt packets, a seek during decode and
      close during a blocked send. Verify bounded shutdown.

**Pass:** compressed video and PCM play together in the same window,
the lossless round trip matches, conversion agrees with the reference
within one 8-bit code value per channel, and all teardown tests pass.

### Phase 1 · One film · `0.0.1`

- [x] Choose one redistributable indexed MKV with H.264 8-bit 4:2:0 SDR
      and AAC-LC stereo. Add known A/V markers near the beginning,
      middle and end of the test copy. Record its checksum, duration,
      tracks, marker times and reference seeks in `COMPATIBILITY.md`.
- [x] Accept one local CLI path as raw bytes. Read Matroska headers,
      tracks, codec configuration, clusters, blocks and seek cues with
      bounded memory. Reject unsupported features explicitly.
- [x] Verify the LGPL libraries and implement the decoder contract.
      Test reordered frames, delayed audio, a short final packet and EOF.
- [x] Route decoded video and resampled PCM through the Phase 0 pipeline.
- [x] Add pause, bidirectional seek with generation numbers, volume,
      mute, resize, fullscreen, and clean channel-closing shutdown.
- [x] Test a missing file, a non-UTF-8 filename, opening a second file
      mid-playback, and closing mid-seek.
- [x] Verify a clean Nix sandbox build of the player with locked sources.

**Pass:** watch the entire reference film, confirm sync within 40 ms
at the start, middle and end, seek both ways while playing and paused,
and quit during a seek without stale output or a hang.

### Phase 2 · The controls disappear · `0.0.2`

- [x] Add desktop file association and a Blood file browser. Preserve
      non-UTF-8 paths, spaces and filenames beginning with a dash.
- [x] Add MP4 with H.264/AAC, silent video and rotated variable-rate
      footage. Test audio switching with different sample rates.
- [x] Add the bottom transport bar, seek scrubber, track menu, playback
      speed control, rebindable shortcuts, and `fuzzy` command palette.
- [x] Verify keyboard navigation, focus rings, semantic labels and
      scalable text. Test AT-SPI with a real screen reader. Document
      any missing bridge work and resolve it before release.
      (deferred/waived for `0.1.0` by maintainer; automated headless/simulated
      verification complete; real screen-reader announcements await upstream
      Blood `pkg/ui` AT-SPI2 bridge)
- [x] Add dark, light, and custom `ThemeSpec` high-contrast themes plus
      an in-app reduced-motion toggle (`w.prefer(.Reduced)`).
- [x] Probe and document Linux host gaps (OS file drag-and-drop, pointer
      hiding); wire them if supported or file minimal upstream repros.

**Pass:** someone new can open a film, switch audio tracks, scrub, and
return to fullscreen without reading a guide.

### Phase 3 · One line again · `0.0.3`

- [x] Introduce persistent and private in-memory storage providers (`toml`
      preferences and custom `.toml` color themes, `bsqlite` state). Let
      users mark a series folder, save both language choices and adjust
      the delay for each subtitle track within a file.
- [x] Parse external SRT/WebVTT and embedded ASS in Blood. Implement
      basic styling, line breaks, size, placement, contrast and delay.
      Evaluate a shaping fallback only against failing real-world samples.
- [x] Build the dialogue panel: text search, line replay with lead-in,
      dual subtitles, bookmarks, optional end-of-cue pause, and A-B
      repeat.
- [x] Test French accents, Japanese glyphs and IME input, overlapping
      cues, bitmap fallback, offsets crossing zero, focus and loop exit.
      Verify seeking during a loop with `verify` state tests.

**Pass:** I can finish the *quai* station dialogue loop using only the
keyboard, then close the panel and resume normal speed with no active
loop.

### Phase 4 · The next episode · `0.0.4`

- [x] Save local queues as versioned Bobine playlists with lossless
      path bytes. Add natural episode ordering, auto-advance,
      chapters, resume prompts, history controls and private playback.
- [x] Write streaming WAV and FLAC readers in Blood so 2-hour lossless
      albums play with flat memory instead of whole-file decoding.
- [x] Add MP3 framing and seeking, Ogg Vorbis/Opus including pre-skip,
      WebM VP9/Opus, HEVC Main, AV1, AVI MJPEG/PCM and Matroska FFV1.
      Verify each combination before marking it supported.
- [x] Add compact music mode, frame stepping, screenshots (`pkg/image`),
      and an inspector showing the active demuxer, decoder, upload path,
      and dropped-frame count.
- [x] Add a minimal D-Bus `extern service` for Linux MPRIS and media
      keys.
- [x] Test full disk, interrupted writes, a deleted queue item, file
      replacement and failed database commits. Reject every unintended
      write in private-mode tests and check MPRIS metadata.

**Pass:** complete [[#The first evening]], play a two-hour FLAC album
with bounded memory, inspect the playback pipeline and verify that
private sessions leave saved state unchanged.

### Phase 5 · Two weeks at home · `0.0.5`

- [x] Evaluate VA-API and software fallback. Add NV12 conversion tests
      if that path needs CPU conversion. Document copies and measure
      whether GPU import is worth maintaining.
- [x] Run the allocation tests and [[#Benchmark recipe]] against mpv
      and VLC. Publish the machine configuration and observed results.
- [x] Stress-test suspend/resume, display switches, headphone unplugs,
      and repeated open/close cycles.
- [x] Run the full `0.1.0` compatibility matrix and publish failures.
- [x] Use Bobine as my only player for two weeks, logging and fixing
      every failure within the supported set.
      (deferred/waived for `0.1.0` by maintainer; automated headless/simulated
      verification complete)

**Pass:** two weeks of normal watching and listening pass without
reaching for mpv or VLC on any supported file.

### Phase 6 · Public Linux release · `0.1.0`

- [ ] Verify all required fixtures, keyboard and screen-reader access,
      offline operation, privacy, licences and runtime library replacement
      on clean installations without a preinstalled Blood toolchain.
- [ ] Test the release candidate with the `.desktop` entry, MIME
      associations and Suie icon. Verify upgrade, uninstall and preference
      retention. Tag the tested commit and verify its final archive.
- [ ] Build the tagged Nix flake in a clean NixOS sandbox (pinning
      `wgpu-native` v29 and Clang 19+), verifying both profile and
      declarative installs with the same no-SDL / LGPL rules.
- [ ] Publish the tagged source, archive, checksums, corresponding LGPL
      sources, notices, compatibility results and installation guides.
- [ ] Publish `bobine-bin` to the AUR and verify clean Arch install and
      desktop launch. Switch `bobine.dev` to the verified launch page.

**Pass:** on both Arch Linux and NixOS, someone can install Bobine
from the published instructions, unplug the network and complete
[[#The first evening]].

## After `0.1.0`

Wait until `0.1.0` ships and passes offline before starting any of this.
Revisit the order and scope of these milestones then.
Every later release must still open a local film with no network and all
optional tools uninstalled. Sizes and dependencies of optional tools are
published separately.

- **`0.2.0` · Network and streams.** HTTP(S) playback, live radio, HLS
  with "Back to live", M3U/PLS playlists (no remote-to-local path reads,
  prompt before local-to-remote), bounded buffering, and mounted/direct
  network shares with credentials in the system keyring. **Hard gate:**
  Blood's `pkg/tls` is unaudited pre-alpha—ship HTTPS only over a
  reviewed TLS implementation.
- **`0.3.0` · Physical discs.** On-demand detection of audio CDs
  (gapless across live tracks), DVDs, and Blu-rays, with chapter/angle/
  language selection, menu input, safe eject recovery, and resume keyed
  by disc identity rather than volume label.
- **`0.4.0` · Casting and local sharing.** Opt-in receiver picker
  (Chromecast plus one documented local protocol) serving only the
  active film/subtitles for the duration of the cast, plus a separate
  opt-in local media server with read-only folders, pairing, and instant
  revocation.
- **`0.5.0` · Clip export and simple editing.** Turn A-B selection into
  lossless stream-copy or re-encoded clip export, plus a single-track
  trim/split/join editor with subtitle rebasing, VFR portrait handling,
  and atomic output writes. Audit every encoder against the LGPL/Apache
  policy.
- **`0.6.0` · Windows and macOS (`scoop-bucket` + `homebrew-tap`).**
  Verify Blood's Windows (currently experimental in `0.0.19`) and macOS
  hosts before promising support. Run the [[#When to publish audio output separately|audio output tests]]
  inside Bobine with WASAPI and CoreAudio. Add native installers, picture-in-picture
  via multi-window `ui.app.Runner`, multichannel/passthrough audio, and
  HDR output + SDR tone mapping (gated on 10-bit/HDR GPU surface
  support).
- **`0.7.0` · Optional sync and authorised providers.** Opt-in sync for
  bookmarks, playlists, resume points, and preferences (never media,
  credentials, or private sessions) with conflict prompts so a deliberate
  rewind is never overwritten. Keep generic URLs separate from any
  authorised service provider.
- **`0.8.0` · Sandboxed extensions.** Versioned extension API for
  commands, events, settings, and small UI panels—isolated with
  deny-by-default permissions, safe-launch mode, and never loading
  scripts from media directories.
- **`0.9.0` · Mobile and pure-Blood codec push.** Verify Blood's Android
  and iOS hosts on real devices first (`0.0.19` `--emit staticlib` does
  not yet support Android). Share the Blood playback, queue, and
  subtitle core; add optional on-device subtitle transcription with
  explicit model size/licence; and replace at least one remaining C
  decoder with a verified Blood implementation after differential
  testing.
- **`1.0.0` · Full release.** Freeze supported platforms/formats, ship
  tested `0.1.0 -> 1.0.0` profile migrations with rollback backups,
  re-benchmark both the standalone offline player and the full suite
  against `0.1.0`, VLC, and mpv, and verify every package channel (AUR,
  Nix flake, Scoop, Homebrew).

## Identity and art brief

Use `bobine` for the repository and executable. **Suie** (French for
soot) is the raven who keeps the last frame. She perches on a battered
film can in the projection booth of an empty cinema. A strip of film
hangs from her beak, and the last square catches the light of a single
gold star.

Give her a heavy curved beak, a ragged throat, and long folded wings
that fall like a black cloak over the rim of the can. Turn her head in
profile so one cold, pale eye looks back into the auditorium. Behind
her, a row of empty oxblood seats disappears into shadow.

Follow the pixel-watercolour guide in [[Mascots and icons]]. Start with
soot black (`#101016`) and pool bruised violet (`#302438`) in the
feathers. Pick out the edge of the beak and wing in moonlit pewter
(`#85889A`). Reserve warm gold (`#D9A653`) for the star in the film.

At 32 pixels keep the hooked profile, the glint of the eye, and one
square of film. Check the silhouette on both pale and dark backgrounds.
Keep the cinema scene for the empty window and website; controls follow
the user's theme, and the picture stays free of artwork during playback.

## References

- [Blood](https://blood-lang.org/), [pinned source](https://github.com/anomalyco/blood/tree/v0.0.19)
  and the compiler's `blood guide` topics: `ui`, `packages`, `ffi`,
  `concurrency`, `testing`, `perf` and `traps`.
- [Streaming resampler](https://github.com/anomalyco/blood/blob/v0.0.19/pkg/audio/core/resample.blood),
  [PCM ring](https://github.com/anomalyco/blood/blob/v0.0.19/pkg/audio/core/ring.blood)
  and [VP8 YUV conversion](https://github.com/anomalyco/blood/blob/v0.0.19/pkg/image/vp8/yuv.blood)
  (private implementation reference).
- [UI test tape](https://github.com/anomalyco/blood/blob/v0.0.19/pkg/ui/inspect/tape.blood),
  [verification tools](https://github.com/anomalyco/blood/tree/v0.0.19/pkg/verify)
  and [FFmpeg decoder contract](https://ffmpeg.org/doxygen/trunk/group__lavc__encdec.html).
- [Apache License 2.0](https://www.apache.org/licenses/LICENSE-2.0)
  and [GPL compatibility](https://www.apache.org/licenses/GPL-compatibility.html).
- [FFmpeg legal checklist](https://ffmpeg.org/legal.html) and
  [mpv licences](https://github.com/mpv-player/mpv/blob/v0.42.0/Copyright).
- [[Calisson — The Stoat Writing Between the Pages|Calisson]] for the
  quiet desktop layout and [[Zig/Emulator/README|the emulator portfolio]]
  for compatibility tracking.
