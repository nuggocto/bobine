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

Clean sandbox builds with Nix are handled in CI.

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

Bobine starts as a single Blood package (`bobine`) with `bobine.main` as the
entry point.

- `package.blood` / `package.lock`: package manifest and pinned dependency lockfile
  (`ui` and `ui.app` from Blood `v0.0.25`).
- `main.blood`: owns the desktop `ui.app.Runner` event loop, window declaration,
  view drawing, and message dispatch.
- `main_tests.blood`: exercises the `ui.app.Runner` lifecycle headlessly through
  `Runner.open_headless` without requiring a live display server.
- `docs/decisions/`: numbered architecture decision records (`NNNN-short-title.md`).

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
