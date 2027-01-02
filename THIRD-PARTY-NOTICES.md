# Third-party notices

Bobine itself is licensed under the Apache License, Version 2.0. See
[LICENSE](LICENSE) for the full text.

Release archives include this file, `LICENSE`, and upstream license texts
under `share/licenses/bobine/` (including verbatim Blood `0.0.30` notices in
`share/licenses/bobine/blood/`).

## Blood toolchain and packages

Bobine is built with Blood `0.0.30` and locked packages from the Blood
repository (`https://github.com/anomalyco/blood`, pinned in
[package.lock](package.lock) at commit
`c28f09053cb2fdabfd3bd6ee6aa8222ad3614309`):

- Direct runtime dependencies: `abi`, `audio`, `ffv1`, `fuzzy`, `ui`,
  `ui.app`, `ui.doc`, `ui.tokens`, `toml`, `bsqlite`, `image`
- Transitive dependencies: `color`, `gpu`, `motion`, `ui.authority`,
  `ui.handoff`, `ui.render_plan`
- Test-only dependency: `verify`

### Blood license (MIT)

```text
MIT License

Copyright (c) 2026 Anomaly

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

### Upstream notices bundled in Blood `0.0.30` (`std` and locked packages)

The components below are incorporated into Blood `0.0.30`'s standard library or
locked packages used by Bobine. Verbatim upstream texts are also shipped in
`share/licenses/bobine/blood/` (`LICENSE`, `THIRD-PARTY-NOTICES.md`,
`UNICODE-LICENSE.txt`).

- **Unicode data and normalization tables** (`std/unicode.blood`,
  `std/text/norm_data.blood`, `std/url/idna/data.blood`) — Copyright ©
  1991-2026 Unicode, Inc., licensed under Unicode License V3 (see
  `share/licenses/bobine/blood/UNICODE-LICENSE.txt`).
- **Zstandard** (`std/compress/deflate/encode/{dp,dispatch}.blood`) —
  Copyright (c) Meta Platforms, Inc. and affiliates. All rights reserved.
  Licensed under the BSD License.
- **libdeflate** (`std/compress/deflate/encode/mid.blood`) — Copyright 2016
  Eric Biggers; Copyright 2024 Google LLC. Licensed under the MIT License.
- **Ghostty / `libghostty-vt`** (`pkg/ui/tokens/kitty.blood`) — Copyright (c)
  Mitchell Hashimoto and Ghostty contributors. Licensed under the MIT License.
- **FDLIBM** (`std/math/{special,exp,trig,atan}.blood`) — `LicenseRef-FDLIBM`
  (Sun Microsystems, Inc., 1993 and 2004 permissive notices):
  ```text
  Copyright (C) 1993 by Sun Microsystems, Inc. All rights reserved.
  Developed at SunPro, a Sun Microsystems, Inc. business.
  Permission to use, copy, modify, and distribute this software is freely
  granted, provided that this notice is preserved.

  Copyright (C) 1993 by Sun Microsystems, Inc. All rights reserved.
  Developed at SunSoft, a Sun Microsystems, Inc. business.
  Permission to use, copy, modify, and distribute this software is freely
  granted, provided that this notice is preserved.

  Copyright 2004 Sun Microsystems, Inc.  All Rights Reserved.
  Permission to use, copy, modify, and distribute this software is freely
  granted, provided that this notice is preserved.
  ```
- **image-rs** (`pkg/image/`) — Copyright (c) PistonDevelopers and image-rs
  contributors. Licensed under MIT OR Apache-2.0.
- **Żmij** (`std/text/{f32,f64}.blood`) — Copyright (c) 2025 Victor Zverovich.
  Licensed under the MIT License.
- **Dragonbox** (`std/text/{f32,f64}.blood`) — Copyright 2020-2025 Junekey Jeon.
  Used by Blood under Apache License 2.0 with LLVM Exceptions.
- **wayland-protocols** (`pkg/ui/linux/third_party/`: `xdg-shell`,
  `xdg-decoration-unstable-v1`, `cursor-shape-v1`, `viewporter`,
  `fractional-scale-v1`) — MIT License:
  - `xdg-shell`: Copyright © 2008-2013 Kristian Høgsberg; Copyright © 2013
    Rafael Antognolli; Copyright © 2013 Jasper St. Pierre; Copyright ©
    2010-2013 Intel Corporation; Copyright © 2015-2017 Samsung Electronics Co.,
    Ltd; Copyright © 2015-2017 Red Hat Inc.
  - `xdg-decoration-unstable-v1`: Copyright © 2018 Simon Ser
  - `cursor-shape-v1`: Copyright 2018 The Chromium Authors; Copyright 2023
    Simon Ser
  - `viewporter`: Copyright © 2013-2016 Collabora, Ltd.
  - `fractional-scale-v1`: Copyright © 2022 Kenny Levinsen
- **wlr-protocols (`wlr-layer-shell`)** (`pkg/ui/linux/protocols/`) —
  Copyright © 2017 Drew DeVault, licensed under HPND-sell-variant:
  ```text
  Copyright © 2017 Drew DeVault

  Permission to use, copy, modify, distribute, and sell this
  software and its documentation for any purpose is hereby granted
  without fee, provided that the above copyright notice appear in
  all copies and that both that copyright notice and this permission
  notice appear in supporting documentation, and that the name of
  the copyright holders not be used in advertising or publicity
  pertaining to distribution of the software without specific,
  written prior permission.  The copyright holders make no
  representations about the suitability of this software for any
  purpose.  It is provided "as is" without express or implied
  warranty.

  THE COPYRIGHT HOLDERS DISCLAIM ALL WARRANTIES WITH REGARD TO THIS
  SOFTWARE, INCLUDING ALL IMPLIED WARRANTIES OF MERCHANTABILITY AND
  FITNESS, IN NO EVENT SHALL THE COPYRIGHT HOLDERS BE LIABLE FOR ANY
  SPECIAL, INDIRECT OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
  WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN
  AN ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING
  OUT OF OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS
  SOFTWARE.
  ```

## wgpu-native

- **Version:** `v29.0.1.1`
- **License:** MIT OR Apache-2.0
- **Source:** <https://github.com/gfx-rs/wgpu-native/releases/tag/v29.0.1.1>
- **Packaging:** Distributed dynamically as `libwgpu_native.so` inside the
  Linux release archive (loaded via `RUNPATH=$ORIGIN/../lib`).

## FFmpeg (LGPL build)

- **Version:** `8.0.1`
- **Libraries:** `libavcodec.so.62` (`libavcodec.so.62.11.100`),
  `libavutil.so.60` (`libavutil.so.60.8.100`)
- **License:** LGPL-2.1-or-later (`--disable-gpl`, `--disable-nonfree`,
  `--disable-version3`). The full license text is in
  [third_party/ffmpeg/COPYING.LGPLv2.1](third_party/ffmpeg/COPYING.LGPLv2.1).
- **Build scope:** Shared libraries only, with no programs, docs, network,
  `libavdevice`, `libavformat`, `libavfilter`, `libswscale`, or `libswresample`.
  `codec/ffmpeg/codec_ffmpeg.c` compiles against unmodified vendored headers in
  `third_party/ffmpeg/include/` and loads both libraries explicitly at runtime
  via `dlopen(..., RTLD_NOW | RTLD_LOCAL)`.

### Corresponding source offer

The exact unmodified upstream source used to build the shipped FFmpeg
libraries is available at:

- **URL:** <https://ffmpeg.org/releases/ffmpeg-8.0.1.tar.xz>
- **SHA-256:** `05ee0b03119b45c0bdb4df654b96802e909e0a752f72e4fe3794f487229e5a41`
- **Build script & flags:** [scripts/build-ffmpeg-lgpl.sh](scripts/build-ffmpeg-lgpl.sh)
  (also copied into `lgpl-source/` in every release archive alongside
  `FFMPEG-SOURCE.txt`).

Bobine does not apply patches to FFmpeg `8.0.1`. If you cannot retrieve the
tarball from the upstream URL above, open an issue on
<https://github.com/nuggocto/bobine> to request the corresponding source for
the release you received.

### Replacing the FFmpeg libraries

You can replace the bundled `libavcodec.so.62*` and `libavutil.so.60*` with
your own ABI-compatible LGPL-2.1-or-later build (major versions 62 and 60)
either by replacing the files in `<install>/lib/` or by pointing Bobine at
another directory:

```sh
./bobine --ffmpeg-lib-dir /path/to/ffmpeg/lib --decode-check <media-file>
BOBINE_FFMPEG_LIB_DIR=/path/to/ffmpeg/lib ./bobine <media-file>
```

Bobine verifies major versions, approved LGPL-2.1 license strings, and
canonical paths before decoding, and prints the loaded `avcodec_path=` and
`avutil_path=` in `--decode-check`. See [docs/install.md](docs/install.md) for
full replacement instructions.

## Transitive and runtime libraries

- **libdav1d** (BSD-2-Clause) — software AV1 decoding via FFmpeg; license text
  in [third_party/dav1d/COPYING](third_party/dav1d/COPYING).
- **libopus** (BSD-3-Clause) — Opus decoding via FFmpeg; license text in
  [third_party/opus/COPYING](third_party/opus/COPYING).
- **libva** / `libva-drm` (MIT) — optional VA-API hardware video decoding via
  FFmpeg; license text in [third_party/libva/COPYING](third_party/libva/COPYING).
- **libdrm** (MIT) — DRM render-node access used by `libva-drm`; license text
  in [third_party/libdrm/COPYING](third_party/libdrm/COPYING).
- **alsa-lib** (LGPL-2.1-or-later) — Linux audio output (`libasound.so.2`),
  linked dynamically against the host library.
- **libdbus-1** (AFL-2.1 OR GPL-2.0-or-later) — optional MPRIS2 media control
  integration, loaded at runtime via `dlopen` only (`mpris/dbus/mpris_dbus.c`).
  Not linked into the `bobine` binary (`DT_NEEDED`).

Other standard Linux system libraries used dynamically at runtime include
`glibc`, `wayland-client`, `libxkbcommon`, `libxcb`, `libxcb-randr`,
`freetype2`, `harfbuzz`, `fontconfig`, `libffi`, `libXau`, `libXdmcp`,
`libglib-2.0`, `libpcre2-8`, `libgraphite2`, `libexpat`, `zlib`, `bzip2`,
`libpng16`, `libbrotlidec`, `libbrotlicommon`, and the Vulkan ICD loader
(`libvulkan`).

Patent notices: codec patent rules vary by jurisdiction. Check applicable
requirements for your country before redistributing binaries or libraries.
