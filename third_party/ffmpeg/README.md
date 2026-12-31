# FFmpeg LGPL build

Bobine decodes H.264, HEVC, VP9, AV1 (via BSD-2-Clause `libdav1d`, or native
`av1` when paired with `av1_vaapi`), MJPEG, AAC, MP3, Vorbis, and Opus (via
BSD-3-Clause `libopus`) with a pinned LGPL-2.1-or-later FFmpeg `8.0.1` build,
with optional VA-API hardware decode via MIT-licensed `libva`, `libva-drm`, and
`libdrm`. It does not link `libavcodec` or `libavutil` into the executable.
`codec/ffmpeg/codec_ffmpeg.c` compiles against the 29 unmodified headers
vendored in [`include/`](include/) and loads `libavutil.so.60` and
`libavcodec.so.62` at runtime with an explicit-path
`dlopen(..., RTLD_NOW | RTLD_LOCAL)`. `readelf -d ./bobine` has no
`libavcodec` or `libavutil` `NEEDED` entry.

The adapter resolves each symbol through `dlsym`, requires runtime major
versions 60 and 62, requires an approved LGPL 2.1 license string from both
libraries, and verifies the canonical loaded paths. It rejects `/usr/lib`,
`/usr/lib64`, `/lib`, `/lib64`, and any path outside the requested library
directory. The system FFmpeg on Arch Linux reports GPLv3 or later and a
different major version, so loading it fails closed.

The full rationale lives in
[`docs/decisions/0006-lgpl-ffmpeg-dlopen-adapter.md`](../../docs/decisions/0006-lgpl-ffmpeg-dlopen-adapter.md).
The LGPL-2.1 text ships as [`COPYING.LGPLv2.1`](COPYING.LGPLv2.1).
External decoder and hardware-acceleration license notices are vendored offline as
[`third_party/dav1d/COPYING`](../dav1d/COPYING) (BSD-2-Clause),
[`third_party/opus/COPYING`](../opus/COPYING) (BSD-3-Clause),
[`third_party/libva/COPYING`](../libva/COPYING) (MIT), and
[`third_party/libdrm/COPYING`](../libdrm/COPYING) (MIT).

## Pinned source

- Version: FFmpeg `8.0.1`
- URL: <https://ffmpeg.org/releases/ffmpeg-8.0.1.tar.xz>
- SHA-256: `05ee0b03119b45c0bdb4df654b96802e909e0a752f72e4fe3794f487229e5a41`

The recipe does not patch the source. If a patch becomes necessary, publish it
with the corresponding source and update the hash check.

## Enabled components

Only `libavcodec` and `libavutil` are built, both as shared libraries. The
configuration disables every other library, program, device, filter and
network path. It enables:

- decoders: `h264`, `hevc`, `vp9`, `av1`, `libdav1d`, `mjpeg`, `aac`, `mp3`, `mp3float`, `vorbis`, `libopus`
- hwaccels: `h264_vaapi`, `hevc_vaapi`, `vp9_vaapi`, `av1_vaapi`, `mjpeg_vaapi`
- parsers: `h264`, `hevc`, `vp9`, `av1`, `mjpeg`, `aac`, `mpegaudio`, `vorbis`, `opus`
- bitstream filters: `h264_mp4toannexb`, `hevc_mp4toannexb`, `aac_adtstoasc`
- external libraries: `libdav1d` (BSD-2-Clause) for software AV1 decoding, `libopus` (BSD-3-Clause) for Opus decoding, and `libva`/`libva-drm`/`libdrm` (MIT) for VA-API hardware decoding (native `av1` attaches to `av1_vaapi`)

GPL, nonfree and version 3 options stay off, so the result is LGPL-2.1-or-later.
The build disables x86 assembly when `nasm` and `yasm` are missing. FFmpeg 8
removed `libpostproc`; the script passes `--disable-postproc` only when the
configure script still accepts it.

## Vendored headers

`third_party/ffmpeg/include/` holds the subset of FFmpeg `8.0.1` public headers
the C adapter compiles against. They are unmodified copies from the pinned
tarball. CI runs `--verify-headers` on every run, so a header whose installed
copy differs from the vendored file fails the build instead of drifting from
the shared libraries the adapter loads.

## Run the script

[`scripts/build-ffmpeg-lgpl.sh`](../../scripts/build-ffmpeg-lgpl.sh) accepts
these options:

```sh
./scripts/build-ffmpeg-lgpl.sh --prefix "$PWD/build/ffmpeg" --work-dir "$PWD/build/ffmpeg-src"
./scripts/build-ffmpeg-lgpl.sh --download-only --work-dir "$PWD/build/ffmpeg-src"
./scripts/build-ffmpeg-lgpl.sh --audit-only "$PWD/build/ffmpeg" --work-dir "$PWD/build/ffmpeg-src"
./scripts/build-ffmpeg-lgpl.sh --audit-only "$PWD/build/ffmpeg" --work-dir "$PWD/build/ffmpeg-src" --verify-headers third_party/ffmpeg/include
./scripts/build-ffmpeg-lgpl.sh --prefix "$PWD/build/ffmpeg" --verify-headers third_party/ffmpeg/include
```

`--audit-only` needs the build tree from `--work-dir` so it can inspect
`ffbuild/config.mak` alongside the installed libraries. `--verify-headers DIR`
walks every file under `DIR` and requires the same relative path in
`<prefix>/include` with identical bytes. It works with `--audit-only` or as a
standalone check with `--prefix`.

The script extracts FFmpeg into `$work_dir/ffmpeg-8.0.1` and writes
`.bobine-ffmpeg-managed` inside that directory. If the directory already exists
without the marker, the script refuses to delete it and exits.

Every build and audit runs with `LC_ALL=C` and `LANG=C`, so `readelf` and `grep`
output does not depend on the host locale, and fails closed on:

- `ffbuild/config.mak` without a `PREFIX=` (written as `prefix=` by FFmpeg's
  configure) matching the requested prefix, or without `CONFIG_AVCODEC=yes`,
  `CONFIG_AVUTIL=yes` and `CONFIG_VAAPI=yes`
- `CONFIG_GPL`, `CONFIG_NONFREE` or `CONFIG_VERSION3` set to `yes`/`1`, or
  `FFMPEG_CONFIGURATION` without `--disable-gpl`, `--disable-nonfree` and
  `--disable-version3`
- `libavcodec.so` or `libavutil.so` with no parsed `(NEEDED)` entries, an
  unparseable `(NEEDED)` line, or a dependency outside `libavutil`, `libdav1d`,
  `libopus`, `libva`, `libva-drm`, `libdrm`, `libc`, `libm`, `libpthread` and `libdl`
- a linked `libdav1d.so*`, `libopus.so*`, `libva.so*`, `libva-drm.so*` or
  `libdrm.so*` that cannot be resolved or lists any `(NEEDED)` entry outside
  `libc`, `libm`, `libpthread`, `libdl`, `libgcc_s`, `ld-linux-x86-64`, `libva`
  and `libdrm`
- `libavcodec.so` not listing `libavutil.so*` in its `NEEDED` entries
- a `pkg-config` prefix that is `/usr` or does not match the requested prefix
- a vendored header that is missing from `<prefix>/include` or differs from the
  installed copy

## Load and swap the libraries

`BOBINE_FFMPEG_LIB_DIR` overrides the library search directory for one process.
An explicit directory argument or environment value fails closed when it is
invalid, `/usr/lib`, or outside the approved license/version checks; it does
not fall back to the libraries beside the executable.

```sh
export BOBINE_FFMPEG_LIB_DIR="$PWD/build/ffmpeg/lib"
./bobine --decode-check fixtures/reference-h264-aac.mkv
```

To test a library swap, copy `libavutil.so.60` and `libavcodec.so.62` with
their targets into another directory and point `--ffmpeg-lib-dir` at it. The
report prints the canonical paths of both loaded libraries, which must resolve
inside that directory:

```sh
swap="$PWD/build/ffmpeg-swap/lib"
mkdir -p "$swap"
cp -a "$PWD/build/ffmpeg/lib"/libav*.so* "$swap/"
./bobine --decode-check fixtures/reference-h264-aac.mkv --ffmpeg-lib-dir "$swap"
```

Running `blood test` with `BOBINE_FFMPEG_LIB_DIR` set runs the live H.264/AAC
integration tests against `fixtures/reference-h264-aac.mkv`; when the variable
is set and probing fails, those tests fail instead of skipping. Without the
variable the pure tests still run and pass.

## LGPL-2.1-or-later obligations

Keep these with every distributed build:

- Load `libavcodec.so` and `libavutil.so` dynamically. Never link the static
  archives into Bobine.
- Ship the LGPL-2.1 text (`COPYING.LGPLv2.1`) and the FFmpeg copyright and
  licence notices.
- Publish the corresponding source for the exact installed library build: the
  pinned tarball, the build script, the `./configure` flags and any patches.
- Make the libraries replaceable by users and test a library swap: replace
  `libavcodec.so.*` and `libavutil.so.*` with another compatible LGPL build,
  then start Bobine and run
  `./bobine --decode-check fixtures/reference-h264-aac.mkv --ffmpeg-lib-dir <dir>`.
  Verify that `avcodec_path=` and `avutil_path=` in the report resolve inside
  that directory and that decoding still succeeds.
- Check codec patent rules separately for each distribution country.
