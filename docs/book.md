# Bobine engineering book

Bobine is an offline-first desktop media player written in Blood (`0.0.25`). The
product specification and acceptance criteria live in [PROJECT.md](../PROJECT.md).
This book tracks how the codebase is set up, structured, and operated today.

## Toolchain and host setup

Bobine pins Blood `0.0.25` in `package.blood` (`toolchain: "0.0.25"`), kept
separate from Bobine's own package version (`0.0.1`).

### Linux x86_64 prerequisites

Building and running the desktop window requires:

- Blood `0.0.25` with its matching `std-store`
- Clang 19+ (`23.1.7` on the reference host)
- `wgpu-native` v29 installed in the standard host layout expected by `pkg/ui`:
  - `/usr/local/include/webgpu/webgpu.h`
  - `/usr/local/include/webgpu/wgpu.h`
  - `/usr/local/lib/libwgpu_native.so`
- System development libraries for Wayland/X11, text shaping, Vulkan, and audio:
  `wayland-client`, `xcb`, `xcb-randr`, `xkbcommon`, `freetype2`, `harfbuzz`,
  `fontconfig`, `vulkan`, `alsa`, and `dbus-1`.

Note on codecs: system `libavcodec` on Arch Linux is built with GPLv3 enabled.
Do not link it into Bobine. Native decoding requires a separate pinned LGPL
FFmpeg build.

CI evaluates the Nix flake with `nix flake check --no-build`. A full offline
Nix sandbox build needs Blood's package cache pinned as a fixed-output
derivation.

## Daily workflow

Run these from the repository root:

- Lock dependencies after changing `package.blood`: `blood pkg lock`
- Fetch locked dependencies: `blood pkg fetch`
- Run tests: `blood test`
- Type-check: `blood check`
- Lint: `blood lint`
- Build: `blood build` (or `blood build --opt 3 --lto thin` for release and benchmarks)
- Run locally: `blood run`

## Current structure

Bobine is a single Blood package (`bobine`) with `bobine.main` as the entry
point.

- `package.blood` / `package.lock`: package manifest and pinned dependency
  lockfile (`ui` and `ui.app` from Blood `v0.0.25`, plus the ALSA C shim).
- `main.blood`: owns the desktop `ui.app.Runner` event loop, keyboard
  bindings, pattern image upload and replacement, CLI parsing, and the
  pattern-check, window-demo, and tone commands.
- `main_tests.blood`: runs the `ui.app.Runner` lifecycle headlessly through
  `Runner.open_headless`, including image upload, replacement, pixel readback,
  release, and quit teardown.
- `fit.blood` / `fit_tests.blood`: zero-allocation aspect-ratio fit for
  letterbox, pillarbox, non-square SAR, and rotation.
- `pattern.blood` / `pattern_tests.blood`: zero-allocation RGBA8 quadrant
  pattern generator used by headless pixel checks and visible windows.
- `audio/output.blood` / `audio/output_tests.blood`: audio output service
  contract, tone generation, fake output layer, and deterministic tests.
- `audio/alsa.blood` / `audio/alsa/audio_alsa.c` / `audio/alsa/audio_alsa.h`:
  ALSA C shim, `AudioOutput.Alsa` layer, and `run_alsa_tone`.
- `docs/decisions/`: numbered architecture decision records
  (`NNNN-short-title.md`).
- `third_party/ffmpeg/README.md` and `scripts/build-ffmpeg-lgpl.sh`: pinned
  LGPL FFmpeg 8.0.1 source details and the build/audit script.
- `flake.nix` / `packaging/nix/package.nix`: Nix flake and package definition
  for sandbox builds; the package expects a pinned Blood package cache.
- `.github/workflows/ci.yml`: Linux tests, lint, build, Vulkan pattern-render
  check, and Nix flake evaluation.

## Diagnostic commands

Run from the repository root after `blood build`:

- `./bobine --pattern-check` opens a headless Vulkan window with
  `Runner.open_headless`, verifies `CAP_UI_SCALE` and a non-empty pixel size,
  uploads Pattern A, reads back BGRA8 pixels, replaces it with Pattern B,
  confirms the pixels changed and match, releases the image, and exits. It
  fails nonzero when `wgpu-native` or Vulkan is missing.
- `./bobine --window-demo [--pattern a|b] [--switch-ms N] [--exit-ms N] [--width W] [--height H]`
  opens a visible window, optionally switches the pattern and exits through
  `Shell.at` deadlines, and prints the final pattern and window size.
- `./bobine --tone [--ms N] [--hz F] [--device NAME]` plays a sine tone
  through ALSA (`default` device, 440 Hz, 1000 ms by default), prints the
  negotiated format, sample rate, channels, buffer and period frames, pause
  support, frame counts, maximum delay, and underruns, and exits 1 with the
  reason when the device cannot open.
- `./scripts/build-ffmpeg-lgpl.sh --help` lists the FFmpeg download, build,
  and audit options documented in `third_party/ffmpeg/README.md`.
- `nix flake check --no-build` evaluates `flake.nix` and
  `packaging/nix/package.nix`; a full build needs the pinned Blood package
  cache.

## Core design constraints

- Keep playback session state, clock math, queue logic, and track selection
  independent of windowing, devices, and filesystem I/O so they run under
  Blood's deterministic simulation layers (`MemFs`, `Tasks.Deterministic`,
  `SimClock`, `verify`, and headless UI tests).
- Keep native bindings (`extern service`) behind narrow adapters with explicit
  symbol lists in `package.blood`. Release builds allow Apache-2.0, permissive,
  and dynamically linked LGPL libraries only.
- Enforce explicit bounds on untrusted media, subtitle, attachment, and playlist
  inputs before allocating or passing slices across FFI.
