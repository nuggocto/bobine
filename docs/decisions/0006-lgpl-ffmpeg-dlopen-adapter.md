# 0006 · LGPL FFmpeg dlopen adapter

- Status: accepted
- Date: 2026-12-28

## Context

Bobine decodes H.264 and AAC with FFmpeg. Linking the system libraries is not an
option: Arch Linux ships FFmpeg 9 in `/usr/lib`, with GPLv3 enabled and
`libavcodec` major 63, while Bobine allows only LGPL-2.1-or-later or permissive
codec libraries. Bobine also needs the pinned FFmpeg `8.0.1` build
(`libavcodec` major 62, `libavutil` major 60) to stay reproducible across Linux
hosts.

FFmpeg headers and the shared libraries therefore come from one pinned source
tarball, but the executable cannot ask the dynamic linker to find them through
`$ORIGIN`: Blood `0.0.25` refuses Linux `-Wl,-rpath,$ORIGIN`. Users must also
be able to replace the FFmpeg shared libraries with another compatible LGPL
build, as LGPL-2.1 section 6 requires.

## Decision

`codec/ffmpeg/codec_ffmpeg.c` compiles against 29 unmodified public headers
vendored under `third_party/ffmpeg/include`; the matching
`third_party/ffmpeg/COPYING.LGPLv2.1` ships beside them. Compile-time
`static_assert`s pin `LIBAVCODEC_VERSION_MAJOR == 62`,
`LIBAVUTIL_VERSION_MAJOR == 60`, packet padding, pointer sizes, and the C
struct sizes, alignments, and field offsets that the Blood FFI structs mirror.
The adapter links only `libdl`; `readelf -d ./bobine` has no `libavcodec` or
`libavutil` `NEEDED` entry.

At runtime `libs_open` resolves a canonical directory from the explicit
`lib_dir` argument, then `BOBINE_FFMPEG_LIB_DIR`, then `<exe_dir>/lib`,
`<exe_dir>/../lib`, and an optional compile-time default directory. The first
two are explicit overrides: an invalid path or a rejected directory fails
immediately and never falls back to the executable-relative search. Each
directory must load `libavutil.so.60` and `libavcodec.so.62` with
`dlopen(path, RTLD_NOW | RTLD_LOCAL)`. Every used symbol comes from an explicit
`dlsym` list with no implicit symbol resolution between the two libraries and
Bobine.

The adapter then checks, in order:

- runtime `avutil_version()` and `avcodec_version()` major numbers match 60
  and 62;
- both license strings pass the approved check (`LGPL version 2.1...`, owner
  prefixed or bare, never `GPL`, `version 3`, or `nonfree`);
- both resolved library paths, obtained with `dlinfo(RTLD_DI_LINKMAP)` and
  confirmed with `dladdr` on a known symbol, are real paths inside the
  requested canonical directory and not under `/usr/lib`, `/usr/lib64`, `/lib`
  or `/lib64`;
- `libavutil` symbols resolved through the `libavcodec` handle (`avutil_version`,
  `avutil_license`, `av_malloc`) resolve via `dladdr` and `realpath` to the
  exact same canonical `libavutil` file loaded from the directory;
- any global-scope (`RTLD_DEFAULT`) definitions of `avutil_version`,
  `av_malloc`, or `avcodec_version` resolve to that same canonical
  `libavutil` or `libavcodec` file, so a preloaded or previously loaded
  FFmpeg copy cannot silently satisfy symbols across prefixes.

Any failure closes the opened libraries and returns a typed status. The
directory check also rejects a stale already-loaded library from another
directory, so a library swap cannot silently keep the old image in use.

The `scripts/build-ffmpeg-lgpl.sh` recipe downloads the pinned `8.0.1` tarball
by SHA-256, builds only shared `libavcodec` and `libavutil` with GPL, nonfree,
version 3, and every unrelated component disabled, and audits
`ffbuild/config.mak`, `readelf` `NEEDED` entries, and `pkg-config` prefixes.
`--verify-headers DIR` walks every vendored header and fails on a missing or
byte-different file in `<prefix>/include`, so the headers used to compile the
adapter cannot drift from the libraries it loads. CI caches the built prefix
and `config.mak`, runs the audit and header check on every run, and exercises
runtime rejection, non-UTF-8 paths, and an explicit library swap through
`./bobine --decode-check` with `BOBINE_FFMPEG_LIB_DIR` forced to a nonexistent
directory so the swap must serve both runtime probing and decoding.

Pure Blood tests in `codec/{trim_color,h264_chroma,fake_decoder,ffmpeg}_tests.blood` cover the C ABI layouts,
license and path validation, stereo trimming, fake decoders, and the negative
`/usr/lib` rejection without any FFmpeg libraries present. Live tests decode
`fixtures/reference-h264-aac.mkv` when a runtime is available; if
`BOBINE_FFMPEG_LIB_DIR` is set and probing fails, the test fails instead of
skipping.

## Trade-offs

Resolving symbols by hand costs an audit layer and a symbol list that must be
updated when the adapter grows, and the build now needs a second artifact
(the LGPL prefix) for live decode tests. In exchange the binary carries no
link-time FFmpeg dependency, failures close on GPL or wrong-major libraries in
system directories, Linux has no `$ORIGIN` dependency, and library swaps are
observable through the canonical-path check and a single `--decode-check`
command. `--verify-headers` turns an FFmpeg header change into a build failure
instead of a silent ABI mismatch.
