# Security policy

## Supported versions

| Version | Supported |
| --- | --- |
| `0.1.x` | Yes |
| `< 0.1.0` | No |

## Threat model

Bobine is an **offline-first local desktop media player**. It does not make
network connections, does not phone home, does not fetch updates, and rejects
URL schemes (`http://`, `https://`, `file://`, and similar operands) before
opening local media or playlists.

Its primary attack surface is **untrusted local files**:

- Containers and streams: Matroska, WebM, MP4, AVI, WAV/RF64, FLAC, MP3, Ogg
  Vorbis, and Ogg Opus.
- External and embedded subtitles: SRT, WebVTT, and ASS/SSA.
- Playlists (`.bobine-playlist`), TOML preferences (`prefs.toml`), and custom
  TOML theme files (`--theme-file`).
- Embedded cover art and metadata tags.

Bobine does not link system GPL FFmpeg. It loads pinned LGPL-2.1-or-later
FFmpeg `8.0.1` (`libavcodec.so.62`, `libavutil.so.60`) dynamically from an
explicit directory via `dlopen(..., RTLD_NOW | RTLD_LOCAL)`, rejecting
`/usr/lib`, `/usr/lib64`, `/lib`, `/lib64`, mismatched major versions, and
unapproved license strings.

## Input bounds and defensive limits

Bobine enforces explicit ceilings before allocating or passing data across FFI:

- **Demuxers & metadata:** bounded packet queues, byte ceilings, and graph-checked
  Matroska `SeekHead` scanning; video dimensions rejected outside `1..=8192`.
- **Matroska attachments:** header-only validation caps individual attachments
  at `16 MiB` and total attachment size at `64 MiB`, rejecting stray, nested,
  or duplicate `FileData` elements on open.
- **Cover art:** decoded and resized up to `512 px` and released on replace and
  exit.
- **Subtitles:** explicit UTF-8 files capped at `8 MiB`; search inputs capped at
  `4,096` UTF-8 bytes; embedded cue and span records share a bounded metadata
  allowance.
- **Configuration & playlists:** `prefs.toml` capped at `256 KiB`, custom themes
  at `64 KiB`, play queues at `10,000` entries, and nested playlists reject
  cycles and excessive depth.
- **Profile permissions:** on Linux, Bobine sets profile directories to `0700`
  and profile files (including SQLite sidecars and atomic temp files) to `0600`.
  If securing the data directory fails, Bobine falls back to in-memory storage.

## `--private` zero-write guarantee

Running with `--private`:

- Never reads or writes `$XDG_CONFIG_HOME/bobine/prefs.toml` or
  `$XDG_DATA_HOME/bobine/bobine.sqlite`.
- Uses an in-memory database for the session and skips resume prompts.
- Omits file paths from `--report`, stdout, and stderr error messages.
- Redacts MPRIS2 metadata (omitting paths, artist, album, artwork URL, and
  duration).
- Requires explicit destination confirmation before saving screenshots or
  playlists, writing nothing until confirmed.

## Reporting a vulnerability

Please do **not** open a public GitHub issue for suspected security
vulnerabilities, crashes with crafted media, sandbox/path traversal bugs, or
`--private` data leaks.

Report vulnerabilities privately through GitHub Security Advisories for
`nuggocto/bobine`:

- <https://github.com/nuggocto/bobine/security/advisories/new>

Include:

- The Bobine version (`bobine --version`) and installation method (tarball,
  AUR `bobine-bin`, Nix flake, or source build).
- Minimal steps to reproduce and, if safe to share, the triggering command line
  and a small synthetic input.
- Whether the issue affects playback, `--decode-check`, `--private`, storage,
  or dynamic library loading.
