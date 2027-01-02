# Installing Bobine

Bobine `0.1.0` ships for Linux `x86_64` as a self-contained `.tar.gz` archive,
an Arch Linux AUR binary package (`bobine-bin`), and a Nix flake.

Bobine is offline-first: after installation it never accesses the network,
checks for updates, or sends telemetry.

## Minimum CPU and glibc requirements

Prebuilt release archives and the AUR `bobine-bin` package are compiled for
**`x86-64-v3`** (AVX2 — Intel Haswell 2013+ / AMD Zen 2017+).

The prebuilt Blood `0.0.30` compiler itself also requires **`x86-64-v3`**, so
building Bobine with `BLOOD_CPU=generic` for older pre-2013 `x86_64` CPUs
without AVX2 requires an `x86-64-v3` build host (or a Nix remote builder):

```sh
# Source build (run on an x86-64-v3 host)
BLOOD_CPU=generic blood build --opt 3 --lto thin

# Flake-native Nix build (no NIX_PATH required)
nix build --impure --expr '
  let
    flake = builtins.getFlake (toString ./.);
    pkgs = flake.inputs.nixpkgs.legacyPackages.x86_64-linux;
  in pkgs.callPackage ./packaging/nix/package.nix { bloodCpu = "generic"; }
'
```

In `configuration.nix` or a custom flake calling `packaging/nix/package.nix`,
set `bloodCpu = "generic"`.

### glibc ABI floor

Prebuilt release binaries inherit the build host's glibc symbol versions. When
built on the Arch Linux release host, the ELF symbol floors measured with
`readelf -V` are:

- `bin/bobine`: `GLIBC_2.38`
- `lib/libwgpu_native.so`: `GLIBC_2.28`
- `lib/libavcodec.so.62`: `GLIBC_2.43`
- `lib/libavutil.so.60`: `GLIBC_2.44`

On older glibc distributions (for example Debian/Ubuntu LTS releases older than
glibc `2.44`), build from source on that target host/container or install via
the Nix flake so all binaries link against a matching glibc.

## Verify your download

Every release publishes `bobine-0.1.0-linux-x86_64.tar.gz` and `SHA256SUMS`.
Always verify the checksum before unpacking:

```sh
# Succeeds even when only the app archive was downloaded:
sha256sum -c --ignore-missing SHA256SUMS

# Or check a single entry directly:
grep -F 'bobine-0.1.0-linux-x86_64.tar.gz' SHA256SUMS | sha256sum -c -
```

You should see:

```text
bobine-0.1.0-linux-x86_64.tar.gz: OK
```

## Direct Linux `x86_64` archive (`.tar.gz`)

The archive contains `bin/bobine`, its private `lib/` directory
(`libwgpu_native.so`, LGPL `libavcodec.so.62`, and `libavutil.so.60`), the
desktop entry, license notices, and `lgpl-source/` metadata. Because `bobine`
uses `RUNPATH=$ORIGIN/../lib`, keep `bin/` and `lib/` in the same prefix.

Install system runtime libraries first (Debian/Ubuntu/Fedora/Arch names vary):
`alsa-lib`, `dav1d`, `opus`, `libva`, `libdrm`, `wayland`, `libxkbcommon`,
`libxcb`, `freetype`, `harfbuzz`, `fontconfig`, `vulkan-loader`, a Vulkan ICD
driver (`vulkan-driver` on Arch, e.g. `vulkan-intel`, `vulkan-radeon`,
`vulkan-nouveau`, `vulkan-swrast`, or `nvidia-utils`), and optionally `dbus`
(for MPRIS2 via `dlopen`) and VA-API drivers (`intel-media-driver` or
`libva-mesa-driver`).

Install into `/opt/bobine` and symlink into `/usr/local/bin`:

```sh
tar -xzf bobine-0.1.0-linux-x86_64.tar.gz
sudo rm -rf /opt/bobine
sudo mv bobine-0.1.0-linux-x86_64 /opt/bobine
sudo ln -sf /opt/bobine/bin/bobine /usr/local/bin/bobine
sudo install -Dm644 /opt/bobine/share/applications/bobine.desktop \
  /usr/share/applications/bobine.desktop
bobine --version
```

`bobine --version` prints `bobine 0.1.0`.

To uninstall a tarball install:

```sh
sudo rm -f /usr/local/bin/bobine /usr/share/applications/bobine.desktop
sudo rm -rf /opt/bobine
```

User preferences (`~/.config/bobine/`) and playback state
(`~/.local/share/bobine/`) are not removed on upgrade or uninstall.

## Arch Linux (AUR `bobine-bin`)

`packaging/aur/PKGBUILD` defines `bobine-bin`, which installs Bobine under
`/opt/bobine`, symlinks `/usr/bin/bobine -> /opt/bobine/bin/bobine`, and
installs the desktop entry, licenses, and documentation.

Install with an AUR helper (or build directly with `makepkg -si`):

```sh
yay -S bobine-bin
# or manually:
git clone https://aur.archlinux.org/bobine-bin.git
cd bobine-bin
makepkg -si
```

Upgrade:

```sh
yay -Syu bobine-bin
```

Uninstall (preserves `~/.config/bobine/` and `~/.local/share/bobine/`):

```sh
sudo pacman -R bobine-bin
```

## NixOS and Nix flakes

Install into your user profile from the `v0.1.0` tag:

```sh
nix profile install github:nuggocto/bobine/v0.1.0
bobine --version
```

For a declarative NixOS configuration, add the flake input and package:

```nix
{
  inputs = {
    nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";
    bobine.url = "github:nuggocto/bobine/v0.1.0";
  };

  outputs = { self, nixpkgs, bobine, ... }: {
    nixosConfigurations.my-host = nixpkgs.lib.nixosSystem {
      system = "x86_64-linux";
      modules = [
        ({ pkgs, ... }: {
          environment.systemPackages = [
            bobine.packages.${pkgs.system}.default
          ];
        })
      ];
    };
  };
}
```

To build for a pre-2013 CPU without AVX2, call `packaging/nix/package.nix`
with `bloodCpu = "generic"`:

```nix
pkgs.callPackage "${bobine}/packaging/nix/package.nix" {
  bloodCpu = "generic";
}
```

## Replacing the LGPL FFmpeg libraries

Bobine loads `libavcodec.so.62` and `libavutil.so.60` dynamically at runtime
via `dlopen`. You can rebuild and substitute compatible LGPL-2.1-or-later
libraries using the shipped build script (see also
[THIRD-PARTY-NOTICES.md](../THIRD-PARTY-NOTICES.md)):

```sh
# Tarball install:
/opt/bobine/lgpl-source/build-ffmpeg-lgpl.sh \
  --prefix "$PWD/custom-ffmpeg" \
  --work-dir "$PWD/custom-ffmpeg-src"

# AUR install (bobine-bin):
/usr/share/doc/bobine-bin/lgpl-source/build-ffmpeg-lgpl.sh \
  --prefix "$PWD/custom-ffmpeg" \
  --work-dir "$PWD/custom-ffmpeg-src"

# Source checkout:
./scripts/build-ffmpeg-lgpl.sh \
  --prefix "$PWD/custom-ffmpeg" \
  --work-dir "$PWD/custom-ffmpeg-src"

# Verify your replacement build loads cleanly:
bobine --ffmpeg-lib-dir "$PWD/custom-ffmpeg/lib" \
  --decode-check <media-file>

# Or override for a single session via environment variable:
BOBINE_FFMPEG_LIB_DIR="$PWD/custom-ffmpeg/lib" bobine <media-file>
```

Check that `--decode-check` prints `avcodec_path=` and `avutil_path=` inside
`$PWD/custom-ffmpeg/lib/` and `avcodec_license="LGPL version 2.1 or later"`.

## Support and security

- Bug reports and release notes: <https://github.com/nuggocto/bobine>
- Compatibility matrix and known gaps: [COMPATIBILITY.md](../COMPATIBILITY.md)
- Security reporting: [SECURITY.md](../SECURITY.md)
- Third-party licenses and source offer: [THIRD-PARTY-NOTICES.md](../THIRD-PARTY-NOTICES.md)
