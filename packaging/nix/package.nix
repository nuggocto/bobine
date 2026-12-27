{
  lib,
  stdenv,
  fetchurl,
  unzip,
  autoPatchelfHook,
  pkg-config,
  glibc,
  llvmPackages_19,
  wayland,
  libxkbcommon,
  libxcb,
  freetype,
  harfbuzz,
  fontconfig,
  alsa-lib,
  vulkan-loader,
  mesa,
  bloodPackageCache ? null,
  bloodCpu ? "x86-64-v3",
}:
let
  bloodVersion = "0.0.25";
  bloodHash = "sha256-DF6Qh37aKhdFANvgLzezWwxedxp+YJGbPrQstRf9foQ=";

  wgpuVersion = "29.0.1.1";
  wgpuHash = "sha256-laTZDAcQBamNA+qzSL6qawfhbrANHc25+DSPdeuX7Fo=";

  bloodToolchain = stdenv.mkDerivation {
    pname = "blood-toolchain";
    version = bloodVersion;

    src = fetchurl {
      url = "https://github.com/anomalyco/blood/releases/download/v${bloodVersion}/blood-${bloodVersion}-linux-x86_64.tar.gz";
      hash = bloodHash;
    };

    sourceRoot = ".";

    nativeBuildInputs = [ autoPatchelfHook ];
    buildInputs = [
      glibc
      stdenv.cc.cc.lib
    ];

    dontConfigure = true;
    dontBuild = true;

    installPhase = ''
      runHook preInstall
      mkdir -p "$out/bin"
      cp -a \
        blood blood-dev LICENSE README.md THIRD-PARTY-NOTICES.md \
        UNICODE-LICENSE.txt share std-store \
        "$out"/
      chmod +x "$out/blood" "$out/blood-dev"
      ln -s ../blood "$out/bin/blood"
      runHook postInstall
    '';
  };

  wgpuNative = stdenv.mkDerivation {
    pname = "wgpu-native";
    version = wgpuVersion;

    src = fetchurl {
      url = "https://github.com/gfx-rs/wgpu-native/releases/download/v${wgpuVersion}/wgpu-linux-x86_64-release.zip";
      hash = wgpuHash;
    };

    sourceRoot = ".";

    nativeBuildInputs = [
      unzip
      autoPatchelfHook
    ];
    buildInputs = [
      glibc
      stdenv.cc.cc.lib
    ];

    dontConfigure = true;
    dontBuild = true;

    installPhase = ''
      runHook preInstall
      mkdir -p "$out/include" "$out/lib"
      cp -a include/webgpu "$out/include/"
      install -m 0755 lib/libwgpu_native.so "$out/lib/libwgpu_native.so"
      runHook postInstall
    '';

    # wgpu-native loads libvulkan.so.1 with dlopen, so it is not a NEEDED entry.
    appendRunpaths = [ "${lib.getLib vulkan-loader}/lib" ];
  };

  includeFlags = map (dir: "-I${dir}") (
    [
      "${lib.getDev wayland}/include"
      "${lib.getDev libxkbcommon}/include"
      "${lib.getDev libxcb}/include"
      "${lib.getDev freetype}/include/freetype2"
      "${lib.getDev harfbuzz}/include/harfbuzz"
      "${lib.getDev fontconfig}/include"
      "${lib.getDev alsa-lib}/include"
      "${wgpuNative}/include"
    ]
  );

  libraryDirs = map (pkg: "${lib.getLib pkg}/lib") [
    wayland
    libxkbcommon
    libxcb
    freetype
    harfbuzz
    fontconfig
    alsa-lib
    vulkan-loader
    mesa
    wgpuNative
  ];
in
stdenv.mkDerivation {
  pname = "bobine";
  version = "0.0.1";

  src = lib.fileset.toSource {
    root = ../..;
    fileset = lib.fileset.unions [
      (lib.fileset.fileFilter (
        file: file.hasExt "blood" || file.hasExt "c" || file.hasExt "h"
      ) ../..)
      ../../package.lock
      ../../LICENSE
    ];
  };

  nativeBuildInputs = [
    pkg-config
    autoPatchelfHook
    llvmPackages_19.clang
    llvmPackages_19.lld
  ];
  buildInputs = [
    wgpuNative
    wayland
    libxkbcommon
    libxcb
    freetype
    harfbuzz
    fontconfig
    alsa-lib
    vulkan-loader
    mesa
    glibc
    stdenv.cc.cc.lib
  ];

  dontConfigure = true;

  # pkg/ui probes headers with __has_include; point Clang at the Nix store, not /usr.
  NIX_CFLAGS_COMPILE = lib.concatStringsSep " " includeFlags;
  # nixpkgs' cc-wrapper prepends -Wl, to NIX_LDFLAGS entries, so rpaths use the
  # raw `-rpath DIR` form; `-Wl,-rpath,DIR` would be wrapped twice.
  NIX_LDFLAGS = lib.concatStringsSep " " (
    map (dir: "-L${dir}") libraryDirs
    ++ map (dir: "-rpath ${dir}") libraryDirs
  );

  BLOOD_BIN = "${bloodToolchain}/blood";
  BLOOD_CC = "${llvmPackages_19.clang}/bin/clang";
  # Linux baseline is x86-64-v3 (Haswell/Zen); pass bloodCpu = "generic" for older CPUs.
  BLOOD_CPU = bloodCpu;
  BLOOD_OFFLINE = "1";

  # A fully offline sandbox build needs a fixed-output store path holding the
  # result of `blood pkg fetch` for package.lock. Its hash is not pinned yet;
  # builds fail before fetching instead of assuming network access.

  # Nix store paths are read-only inputs owned by another UID; Blood rejects a
  # package cache it does not own, so preBuild copies it into $TMPDIR.
  preBuild = ''
    export HOME="$TMPDIR"
    export BLOOD_CACHE_DIR="$TMPDIR/blood-cache"
    if [ -z "''${BLOOD_PKG_CACHE:-}" ]; then
      echo "error: Blood's package cache is not pinned as a fixed-output derivation." >&2
      echo "Pass bloodPackageCache = <BLOOD_PKG_CACHE directory from 'blood pkg fetch'>." >&2
      exit 1
    fi
    pkg_cache_copy="$TMPDIR/blood-pkg-cache"
    rm -rf -- "$pkg_cache_copy"
    mkdir -p -- "$pkg_cache_copy"
    cp -R --no-preserve=mode -- "$BLOOD_PKG_CACHE/." "$pkg_cache_copy/"
    chmod -R u+w -- "$pkg_cache_copy"
    export BLOOD_PKG_CACHE="$pkg_cache_copy"
  '';
  BLOOD_PKG_CACHE = if bloodPackageCache == null then "" else toString bloodPackageCache;

  buildPhase = ''
    runHook preBuild
    "$BLOOD_BIN" pkg fetch --offline
    "$BLOOD_BIN" test
    "$BLOOD_BIN" check
    "$BLOOD_BIN" lint
    "$BLOOD_BIN" build
    runHook postBuild
  '';

  installPhase = ''
    runHook preInstall
    install -Dm755 bobine "$out/bin/bobine"
    install -Dm644 LICENSE "$out/share/licenses/bobine/LICENSE"
    runHook postInstall
  '';

  meta = {
    description = "Offline-first desktop media player written in Blood";
    homepage = "https://bobine.dev";
    license = lib.licenses.asl20;
    mainProgram = "bobine";
    platforms = [ "x86_64-linux" ];
  };
}
