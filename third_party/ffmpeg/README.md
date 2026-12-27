# FFmpeg LGPL build

Bobine plans to link a pinned build of FFmpeg for H.264 and AAC software
decoding once native decoders are integrated. The current executable does not
link FFmpeg yet. Because the system FFmpeg on Arch Linux reports GPLv3 or
later, future builds that enable native decoding will ship their own
LGPL-2.1-or-later libraries.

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

- decoders: `h264`, `aac`
- parsers: `h264`, `aac`
- bitstream filters: `h264_mp4toannexb`, `aac_adtstoasc`

GPL, nonfree and version 3 options stay off, so the result is LGPL-2.1-or-later.
The build disables x86 assembly when `nasm` and `yasm` are missing. FFmpeg 8
removed `libpostproc`; the script passes `--disable-postproc` only when the
configure script still accepts it.

## Run the script

[`scripts/build-ffmpeg-lgpl.sh`](../../scripts/build-ffmpeg-lgpl.sh) accepts
these options:

```sh
./scripts/build-ffmpeg-lgpl.sh --prefix "$PWD/build/ffmpeg" --work-dir "$PWD/build/ffmpeg-src"
./scripts/build-ffmpeg-lgpl.sh --download-only --work-dir "$PWD/build/ffmpeg-src"
./scripts/build-ffmpeg-lgpl.sh --audit-only "$PWD/build/ffmpeg" --work-dir "$PWD/build/ffmpeg-src"
```

`--audit-only` needs the build tree from `--work-dir` so it can inspect
`ffbuild/config.mak` alongside the installed libraries.

The script extracts FFmpeg into `$work_dir/ffmpeg-8.0.1` and writes
`.bobine-ffmpeg-managed` inside that directory. If the directory already exists
without the marker, the script refuses to delete it and exits.

Every build and audit runs with `LC_ALL=C` and `LANG=C`, so `readelf` and `grep`
output does not depend on the host locale, and fails closed on:

- `ffbuild/config.mak` without a `PREFIX=` (written as `prefix=` by FFmpeg's
  configure) matching the requested prefix, or without `CONFIG_AVCODEC=yes` and
  `CONFIG_AVUTIL=yes`
- `CONFIG_GPL`, `CONFIG_NONFREE` or `CONFIG_VERSION3` set to `yes`/`1`, or
  `FFMPEG_CONFIGURATION` without `--disable-gpl`, `--disable-nonfree` and
  `--disable-version3`
- `libavcodec.so` or `libavutil.so` with no parsed `(NEEDED)` entries, an
  unparseable `(NEEDED)` line, or a dependency outside `libavutil`, `libc`,
  `libm`, `libpthread` and `libdl`
- `libavcodec.so` not listing `libavutil.so*` in its `NEEDED` entries
- a `pkg-config` prefix that is `/usr` or does not match the requested prefix

## LGPL-2.1-or-later obligations

Keep these with every distributed build:

- Link `libavcodec.so` and `libavutil.so` dynamically. Never link the static
  archives into Bobine.
- Ship the LGPL-2.1 text and the FFmpeg copyright and licence notices.
- Publish the corresponding source for the exact installed library build: the
  pinned tarball, the build script, the `./configure` flags and any patches.
- Make the libraries replaceable by users and test a library swap: replace
  `libavcodec.so.*` and `libavutil.so.*` with another compatible LGPL build,
  then start Bobine and decode H.264/AAC files. Verify that loading resolves to
  the replacement and that playback still works.
- Check codec patent rules separately for each distribution country.
