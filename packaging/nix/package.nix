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
  dbus,
  dav1d,
  libopus,
  libva,
  libdrm,
  vulkan-loader,
  mesa,
  git,
  cacert,
  binutils,
  desktop-file-utils,
  bloodPackageCache ? null,
  bloodCpu ? "x86-64-v3",
}:
let
  bloodVersion = "0.0.30";
  bloodHash = "sha256-Y0cJpd89zqC2kirW1IxCbP6SmH8UV8ShPmeKtJFc8as=";

  ffmpegVersion = "8.0.1";
  ffmpegHash = "sha256-Be4LAxGbRcC9tN9lS5aALpCeCnUvcuT+N5T0hyKeWkE=";

  wgpuVersion = "29.0.1.1";
  wgpuHash = "sha256-laTZDAcQBamNA+qzSL6qawfhbrANHc25+DSPdeuX7Fo=";

  # Sandboxed Blood tests get a scrubbed environment, so the loader must find
  # Mesa's lavapipe ICD through its built-in search path instead of VK_* vars.
  mesaVulkanIcd = stdenv.mkDerivation {
    pname = "mesa-vulkan-lavapipe-icd";
    version = "1";

    dontUnpack = true;
    dontConfigure = true;
    dontBuild = true;

    installPhase = ''
      mkdir -p "$out/share/vulkan/icd.d"
      for icd in ${mesa}/share/vulkan/icd.d/lvp_icd*.json; do
        ln -s "$icd" "$out/share/vulkan/icd.d/"
      done
    '';
  };

  vulkanLoader = vulkan-loader.overrideAttrs (old: {
    cmakeFlags =
      (builtins.filter (flag: !(lib.hasPrefix "-DSYSCONFDIR=" flag)) (old.cmakeFlags or [ ]))
      ++ [ "-DSYSCONFDIR=${mesaVulkanIcd}/share" ];
  });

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
    appendRunpaths = [ "${lib.getLib vulkanLoader}/lib" ];
  };

  # Mirror scripts/build-ffmpeg-lgpl.sh exactly; the audit fails closed if the
  # configuration drifts from LGPL-2.1-or-later or links unexpected libraries.
  ffmpegLgpl = stdenv.mkDerivation {
    pname = "ffmpeg-lgpl";
    version = ffmpegVersion;

    src = fetchurl {
      url = "https://ffmpeg.org/releases/ffmpeg-${ffmpegVersion}.tar.xz";
      hash = ffmpegHash;
    };

    nativeBuildInputs = [
      pkg-config
      binutils
    ];
    buildInputs = [
      dav1d
      libopus
      libva
      libdrm
    ];

    enableParallelBuilding = true;

    configurePhase = ''
      runHook preConfigure
      ./configure \
        --prefix="$out" \
        --disable-everything \
        --disable-autodetect \
        --enable-shared \
        --disable-static \
        --disable-programs \
        --disable-doc \
        --disable-debug \
        --disable-network \
        --disable-avdevice \
        --disable-avformat \
        --disable-avfilter \
        --disable-swscale \
        --disable-swresample \
        --enable-avcodec \
        --enable-avutil \
        --enable-libdav1d \
        --enable-libopus \
        --enable-vaapi \
        --enable-hwaccel=h264_vaapi,hevc_vaapi,vp9_vaapi,av1_vaapi,mjpeg_vaapi \
        --enable-decoder=h264,hevc,vp9,av1,libdav1d,mjpeg,aac,mp3,mp3float,vorbis,libopus \
        --enable-parser=h264,hevc,vp9,av1,mjpeg,aac,mpegaudio,vorbis,opus \
        --enable-bsf=h264_mp4toannexb,hevc_mp4toannexb,aac_adtstoasc \
        --enable-pic \
        --enable-stripping \
        --disable-gpl \
        --disable-nonfree \
        --disable-version3 \
        --disable-x86asm
      runHook postConfigure
    '';

    postInstall = ''
      export LC_ALL=C
      export LANG=C

      config_mak="ffbuild/config.mak"
      if [ ! -f "$config_mak" ]; then
        echo "error: missing $config_mak" >&2
        exit 1
      fi

      expected_prefix="$(realpath -m -- "$out")"
      prefix_count="$(grep -cE '^(PREFIX|prefix)=' "$config_mak" || true)"
      if [ "$prefix_count" -ne 1 ]; then
        echo "error: $config_mak must contain exactly one PREFIX= line" >&2
        exit 1
      fi
      config_prefix="$(sed -nE 's/^(PREFIX|prefix)=//p' "$config_mak")"
      if [ -z "$config_prefix" ]; then
        echo "error: $config_mak has an empty PREFIX=" >&2
        exit 1
      fi
      if [ "$(realpath -m -- "$config_prefix")" != "$expected_prefix" ]; then
        echo "error: $config_mak PREFIX is $config_prefix, expected $expected_prefix" >&2
        exit 1
      fi

      for component in AVCODEC AVUTIL VAAPI; do
        if ! grep -Eq "^[[:space:]]*CONFIG_''${component}=yes[[:space:]]*$" "$config_mak"; then
          echo "error: $config_mak does not set CONFIG_''${component}=yes" >&2
          exit 1
        fi
      done

      for flag in GPL NONFREE VERSION3; do
        if grep -Eq "^[[:space:]]*CONFIG_''${flag}=(yes|1)[[:space:]]*$" "$config_mak"; then
          echo "error: $config_mak enables CONFIG_''${flag}" >&2
          exit 1
        fi
      done

      config_line="$(grep -m1 -E '^[[:space:]]*FFMPEG_CONFIGURATION=' "$config_mak" || true)"
      if [ -z "$config_line" ]; then
        echo "error: $config_mak lacks FFMPEG_CONFIGURATION" >&2
        exit 1
      fi
      config_line="''${config_line#*FFMPEG_CONFIGURATION=}"
      for flag in gpl nonfree version3; do
        if ! grep -Eq -- "(^|[[:space:]'\"])--disable-''${flag}([[:space:]'\"]|$)" <<< "$config_line"; then
          echo "error: $config_mak FFMPEG_CONFIGURATION is missing --disable-''${flag}" >&2
          exit 1
        fi
      done

      allowed="libavutil libdav1d libopus libva libva-drm libdrm libc libm libpthread libdl"
      allowed_ext="libc libm libpthread libdl libgcc_s ld-linux-x86-64 libva libdrm"
      allowed_transitive="libc libm libpthread libdl libgcc_s ld-linux-x86-64"
      audit_ext() {
        local lib_path="$1"
        local ext_needed="$2"
        local fallback_dir="$3"
        local visited="''${4:- }"
        local is_transitive="''${5:-0}"
        local allowed_set="$allowed_ext"
        if [ "$is_transitive" -eq 1 ]; then
          allowed_set="$allowed_transitive"
        fi
        case "$visited" in
          *" $ext_needed "*) return 0 ;;
        esac
        visited="''${visited}''${ext_needed} "
        local ext_path=""
        if command -v ldd >/dev/null 2>&1; then
          while IFS= read -r line; do
            if [[ "$line" =~ ^[[:space:]]*([^[:space:]]+)[[:space:]]*=\>[[:space:]]*([^[:space:]]+) ]]; then
              if [ "''${BASH_REMATCH[1]}" = "$ext_needed" ]; then
                ext_path="''${BASH_REMATCH[2]}"
                break
              fi
            fi
          done < <(ldd "$lib_path" 2>/dev/null || true)
        fi
        if [ -z "$ext_path" ] || [ "$ext_path" = "not" ] || [ ! -e "$ext_path" ]; then
          ext_path="$fallback_dir/$ext_needed"
        fi
        if [ ! -e "$ext_path" ]; then
          echo "error: could not resolve linked $ext_needed for audit" >&2
          exit 1
        fi
        local ext_entries
        ext_entries="$(readelf -d "$ext_path")"
        local ext_count=0
        local children=()
        while IFS= read -r line; do
          [[ "$line" == *"(NEEDED)"* ]] || continue
          if [[ "$line" =~ \(NEEDED\).*Shared[[:space:]]+library:[[:space:]]+\[(.+)\] ]]; then
            needed="''${BASH_REMATCH[1]}"
          else
            echo "error: $ext_needed has an unparseable NEEDED entry: $line" >&2
            exit 1
          fi
          if [ -z "$needed" ]; then
            echo "error: $ext_needed has an empty NEEDED library name" >&2
            exit 1
          fi
          ext_count=$((ext_count + 1))
          base="''${needed%%.so*}"
          if [ -z "$base" ] || [ "$base" = "$needed" ]; then
            echo "error: $ext_needed links an unexpected library entry: $needed" >&2
            exit 1
          fi
          case " $allowed_set " in
            *" $base "*) ;;
            *)
              echo "error: $ext_needed links a disallowed library: $needed" >&2
              exit 1
              ;;
          esac
          if [ "$is_transitive" -eq 0 ] && [ "$base" = "libdrm" ]; then
            children+=("$needed")
          fi
        done <<< "$ext_entries"
        if [ "$ext_count" -eq 0 ]; then
          echo "error: $ext_needed has no parsed NEEDED entries" >&2
          exit 1
        fi
        for child in "''${children[@]}"; do
          audit_ext "$ext_path" "$child" "${lib.getLib libdrm}/lib" "$visited" 1
        done
      }
      for lib in libavcodec.so libavutil.so; do
        lib_path="$out/lib/$lib"
        if [ ! -e "$lib_path" ]; then
          echo "error: missing installed library: $lib_path" >&2
          exit 1
        fi

        needed_entries="$(readelf -d "$lib_path")"
        needed_count=0
        has_libavutil=0
        ext_to_audit=()
        while IFS= read -r line; do
          [[ "$line" == *"(NEEDED)"* ]] || continue
          if [[ "$line" =~ \(NEEDED\).*Shared[[:space:]]+library:[[:space:]]+\[(.+)\] ]]; then
            needed="''${BASH_REMATCH[1]}"
          else
            echo "error: $lib has an unparseable NEEDED entry: $line" >&2
            exit 1
          fi
          if [ -z "$needed" ]; then
            echo "error: $lib has an empty NEEDED library name" >&2
            exit 1
          fi
          needed_count=$((needed_count + 1))
          if [[ "$needed" == libavutil.so* ]]; then
            has_libavutil=1
          fi
          base="''${needed%%.so*}"
          if [ -z "$base" ] || [ "$base" = "$needed" ]; then
            echo "error: $lib links an unexpected library entry: $needed" >&2
            exit 1
          fi
          case "$base" in
            libdav1d | libopus | libva | libva-drm | libdrm)
              ext_to_audit+=("$needed")
              ;;
          esac
          case " $allowed " in
            *" $base "*) ;;
            *)
              echo "error: $lib links a disallowed library: $needed" >&2
              exit 1
              ;;
          esac
        done <<< "$needed_entries"

        if [ "$needed_count" -eq 0 ]; then
          echo "error: $lib has no parsed NEEDED entries" >&2
          exit 1
        fi
        if [ "$lib" = "libavcodec.so" ] && [ "$has_libavutil" -ne 1 ]; then
          echo "error: $lib does not list libavutil.so* in its NEEDED entries" >&2
          exit 1
        fi
        for ext_needed in "''${ext_to_audit[@]}"; do
          case "''${ext_needed%%.so*}" in
            libdav1d) ext_dir="${lib.getLib dav1d}/lib" ;;
            libopus) ext_dir="${lib.getLib libopus}/lib" ;;
            libva | libva-drm) ext_dir="${lib.getLib libva}/lib" ;;
            libdrm) ext_dir="${lib.getLib libdrm}/lib" ;;
            *) ext_dir="$out/lib" ;;
          esac
          audit_ext "$lib_path" "$ext_needed" "$ext_dir"
        done
      done

      for lib in libavcodec libavutil; do
        if ! pc_prefix="$(PKG_CONFIG_LIBDIR="$out/lib/pkgconfig" PKG_CONFIG_PATH= pkg-config --variable=prefix "$lib")"; then
          echo "error: pkg-config cannot read $lib from $out/lib/pkgconfig" >&2
          exit 1
        fi
        if [ -z "$pc_prefix" ]; then
          echo "error: pkg-config returned an empty prefix for $lib" >&2
          exit 1
        fi
        pc_prefix="$(realpath -m -- "$pc_prefix")"
        if [ "$pc_prefix" = "/usr" ]; then
          echo "error: pkg-config prefix for $lib is /usr" >&2
          exit 1
        fi
        if [ "$pc_prefix" != "$expected_prefix" ]; then
          echo "error: pkg-config prefix for $lib is $pc_prefix, expected $expected_prefix" >&2
          exit 1
        fi
      done
    '';
  };

  defaultBloodPackageCache = stdenv.mkDerivation {
    pname = "bobine-blood-pkg-cache";
    version = "0.0.1";

    src = lib.fileset.toSource {
      root = ../..;
      fileset = lib.fileset.unions [
        ../../package.blood
        ../../package.lock
      ];
    };

    nativeBuildInputs = [
      git
      cacert
    ];

    outputHashMode = "recursive";
    outputHashAlgo = "sha256";
    outputHash = "sha256-JVWHDviufxmxWitj/pEV5/nWW7Na8y1eQDuW70xFzuM=";

    dontConfigure = true;
    dontBuild = true;
    dontFixup = true;

    installPhase = ''
      export HOME="$TMPDIR"
      export SSL_CERT_FILE="${cacert}/etc/ssl/certs/ca-bundle.crt"
      export GIT_SSL_CAINFO="${cacert}/etc/ssl/certs/ca-bundle.crt"
      export BLOOD_PKG_CACHE="$out"
      mkdir -p "$out"
      "${bloodToolchain}/blood" pkg fetch
      # Strip the bare git mirror; `blood --frozen pkg fetch` validates the
      # 18 content-addressed package directories and receipt files offline.
      rm -rf "$out/git"
    '';
  };

  effectivePackageCache =
    if bloodPackageCache == null then defaultBloodPackageCache else bloodPackageCache;

  buildLibraries = [
    wgpuNative
    wayland
    libxkbcommon
    libxcb
    freetype
    harfbuzz
    fontconfig
    alsa-lib
    vulkanLoader
    mesa
    ffmpegLgpl
    glibc
    stdenv.cc.cc.lib
  ];

  extraHeaderDirs = [
    "${lib.getDev freetype}/include/freetype2"
    "${lib.getDev harfbuzz}/include/harfbuzz"
  ];
  extraHeaderArgument = map (dir: "\"${dir}\"") extraHeaderDirs;

  # Blood confines external package C headers to the compiler prefix or system
  # paths. Nix store headers live outside those roots, so stage a merged include
  # tree under a wrapper compiler prefix for the sandboxed native build.
  nativeClang = stdenv.mkDerivation {
    pname = "bobine-native-clang";
    version = "19";

    dontUnpack = true;
    dontConfigure = true;
    dontBuild = true;

    buildInputs = buildLibraries;

    installPhase = ''
      mkdir -p "$out/bin" "$out/include" "$out/lib"

      {
        echo "#!${stdenv.shell}"
        echo 'exec "${llvmPackages_19.clang}/bin/clang" -nostdinc "$@"'
      } > "$out/bin/clang"
      chmod +x "$out/bin/clang"

      ln -s "${llvmPackages_19.clang}/resource-root/include" "$out/lib/clang"

      seen=" "
      copy_headers() {
        local dir="$1"
        [ -d "$dir" ] || return 0
        case "$seen" in
          *" $dir "*) return 0 ;;
        esac
        seen="$seen$dir "
        cp -rL --no-preserve=mode -- "$dir/." "$out/include/"
      }

      set -- $NIX_CFLAGS_COMPILE
      while [ $# -gt 0 ]; do
        case "$1" in
          -isystem|-idirafter|-I)
            copy_headers "$2"
            shift 2
            ;;
          -I?*)
            copy_headers "''${1#-I}"
            shift
            ;;
          *)
            shift
            ;;
        esac
      done
      for dir in ${lib.concatStringsSep " " extraHeaderArgument}; do
        copy_headers "$dir"
      done
    '';
  };

  compileFlags = lib.concatStringsSep " " [
    "-isystem ${llvmPackages_19.clang}/resource-root/include"
    "-isystem ${nativeClang}/include"
    "-DBOBINE_FFMPEG_DEFAULT_LIB_DIR=\"${ffmpegLgpl}/lib\""
  ];

  libraryDirs = map (pkg: "${lib.getLib pkg}/lib") [
    wayland
    libxkbcommon
    libxcb
    freetype
    harfbuzz
    fontconfig
    alsa-lib
    vulkanLoader
    mesa
    wgpuNative
  ];
in
stdenv.mkDerivation {
  pname = "bobine";
  version = "0.1.0";

  src = lib.fileset.toSource {
    root = ../..;
    fileset = lib.fileset.unions [
      (lib.fileset.fileFilter (
        file: file.hasExt "blood" || file.hasExt "c" || file.hasExt "h"
      ) ../..)
      ../../package.lock
      ../../LICENSE
      ../../THIRD-PARTY-NOTICES.md
      ../../packaging/linux/bobine.desktop
      ../../fixtures
      ../../third_party/ffmpeg/COPYING.LGPLv2.1
      ../../third_party/dav1d/COPYING
      ../../third_party/opus/COPYING
      ../../third_party/libva/COPYING
      ../../third_party/libdrm/COPYING
    ];
  };

  nativeBuildInputs = [
    pkg-config
    autoPatchelfHook
    llvmPackages_19.clang
    llvmPackages_19.lld
    binutils
    glibc.bin
    desktop-file-utils
  ];
  buildInputs = buildLibraries;

  # mpris_dbus.c loads libdbus-1.so.3 via dlopen, so keep it on RUNPATH.
  appendRunpaths = [ "${lib.getLib dbus}/lib" ];

  dontConfigure = true;

  # pkg/ui probes headers with __has_include; point Clang at the staged headers.
  # cc-wrapper splits NIX_CFLAGS_COMPILE on spaces without shell quote removal, so
  # the literal double quotes stay attached to the macro value for Clang.
  NIX_CFLAGS_COMPILE = compileFlags;
  # nixpkgs' cc-wrapper prepends -Wl, to NIX_LDFLAGS entries, so rpaths use the
  # raw `-rpath DIR` form; `-Wl,-rpath,DIR` would be wrapped twice.
  NIX_LDFLAGS = lib.concatStringsSep " " (
    map (dir: "-L${dir}") libraryDirs
    ++ map (dir: "-rpath ${dir}") libraryDirs
  );

  BLOOD_BIN = "${bloodToolchain}/blood";
  BLOOD_CC = "${nativeClang}/bin/clang";
  # Linux baseline is x86-64-v3 (Haswell/Zen); pass bloodCpu = "generic" for older CPUs.
  BLOOD_CPU = bloodCpu;
  BLOOD_OFFLINE = "1";

  # Nix store paths are read-only inputs owned by another UID; Blood rejects a
  # package cache it does not own, so preBuild copies it into $TMPDIR.
  preBuild = ''
    export HOME="$TMPDIR"
    export BLOOD_CACHE_DIR="$TMPDIR/blood-cache"
    # Setup hooks append store include dirs after the staged headers; drop them so
    # Blood only sees headers inside the staged prefix and the Clang resource dir.
    export NIX_CFLAGS_COMPILE=${lib.escapeShellArg compileFlags}

    header_count=0
    while IFS= read -r -d "" header; do
      rel="''${header#third_party/ffmpeg/include/}"
      if ! cmp -s -- "$header" "${ffmpegLgpl}/include/$rel"; then
        echo "error: vendored FFmpeg header $header differs from ${ffmpegLgpl}/include/$rel" >&2
        exit 1
      fi
      header_count=$((header_count + 1))
    done < <(find third_party/ffmpeg/include -type f -print0 | sort -z)
    if [ "$header_count" -eq 0 ]; then
      echo "error: no vendored FFmpeg headers found" >&2
      exit 1
    fi

    pkg_cache_copy="$TMPDIR/blood-pkg-cache"
    rm -rf -- "$pkg_cache_copy"
    mkdir -p -- "$pkg_cache_copy"
    cp -R --no-preserve=mode -- "${effectivePackageCache}/." "$pkg_cache_copy/"
    chmod -R u+w -- "$pkg_cache_copy"
    export BLOOD_PKG_CACHE="$pkg_cache_copy"
  '';

  buildPhase = ''
    runHook preBuild

    desktop-file-validate packaging/linux/bobine.desktop

    icd_dir="${mesa}/share/vulkan/icd.d"
    icd="$(find "$icd_dir" -maxdepth 1 -type f \
      \( -name 'lvp_icd*.json' -o -name '*lavapipe*.json' \) 2>/dev/null \
      | sort | head -n 1 || true)"
    if [ -z "$icd" ]; then
      echo "error: no Mesa lavapipe Vulkan ICD found in $icd_dir" >&2
      exit 1
    fi
    export VK_ICD_FILENAMES="$icd"
    export VK_DRIVER_FILES="$icd"

    export BOBINE_FFMPEG_LIB_DIR="${ffmpegLgpl}/lib"

    "$BLOOD_BIN" --frozen pkg fetch
    "$BLOOD_BIN" --frozen pkg lock
    BLOOD_JOBS=2 "$BLOOD_BIN" test
    "$BLOOD_BIN" check
    "$BLOOD_BIN" lint
    "$BLOOD_BIN" build --opt 3 --lto thin

    ./bobine --version | grep -Fx 'bobine 0.1.0'
    ./bobine --pattern-check
    env -u BOBINE_FFMPEG_LIB_DIR ./bobine --decode-check fixtures/reference-h264-aac.mkv
    env -u BOBINE_FFMPEG_LIB_DIR ./bobine --decode-check fixtures/reference-h264-aac.mp4
    env -u BOBINE_FFMPEG_LIB_DIR ./bobine --decode-check fixtures/reference-vp9-opus.webm
    env -u BOBINE_FFMPEG_LIB_DIR ./bobine --decode-check fixtures/reference-av1-opus.webm
    env -u BOBINE_FFMPEG_LIB_DIR ./bobine --decode-check fixtures/reference-mjpeg-pcm.avi
    env -u BOBINE_FFMPEG_LIB_DIR ./bobine --decode-check fixtures/reference-16bit-stereo.flac

    readelf -d ./bobine > "$TMPDIR/bobine.dynamic"
    grep -q 'libwgpu_native\.so' "$TMPDIR/bobine.dynamic"
    for forbidden in libavcodec libavutil libx264 libx265 libfdk-aac libavformat libavfilter libswscale libswresample libpostproc libSDL libSDL2 libSDL3; do
      if grep -Eq "\(NEEDED\).*$forbidden" "$TMPDIR/bobine.dynamic"; then
        echo "error: bobine must not link $forbidden" >&2
        exit 1
      fi
    done
    ldd_out="$(ldd ./bobine)"
    test -n "$ldd_out"
    if grep -Fq 'not found' <<< "$ldd_out"; then
      echo "error: bobine has unresolved shared libraries" >&2
      printf '%s\n' "$ldd_out" >&2
      exit 1
    fi
    for forbidden_rt in libSDL libavcodec libavutil; do
      if grep -Fq "$forbidden_rt" <<< "$ldd_out"; then
        echo "error: bobine must not load $forbidden_rt at runtime" >&2
        exit 1
      fi
    done

    runHook postBuild
  '';

  installPhase = ''
    runHook preInstall
    install -Dm755 bobine "$out/bin/bobine"
    install -Dm644 LICENSE "$out/share/licenses/bobine/LICENSE"
    install -Dm644 THIRD-PARTY-NOTICES.md "$out/share/licenses/bobine/THIRD-PARTY-NOTICES.md"
    install -Dm644 third_party/ffmpeg/COPYING.LGPLv2.1 "$out/share/licenses/bobine/COPYING.LGPLv2.1"
    install -Dm644 third_party/dav1d/COPYING "$out/share/licenses/bobine/dav1d/COPYING"
    install -Dm644 third_party/opus/COPYING "$out/share/licenses/bobine/opus/COPYING"
    install -Dm644 third_party/libva/COPYING "$out/share/licenses/bobine/libva/COPYING"
    install -Dm644 third_party/libdrm/COPYING "$out/share/licenses/bobine/libdrm/COPYING"
    install -Dm644 "${bloodToolchain}/LICENSE" "$out/share/licenses/bobine/blood/LICENSE"
    install -Dm644 "${bloodToolchain}/THIRD-PARTY-NOTICES.md" "$out/share/licenses/bobine/blood/THIRD-PARTY-NOTICES.md"
    install -Dm644 "${bloodToolchain}/UNICODE-LICENSE.txt" "$out/share/licenses/bobine/blood/UNICODE-LICENSE.txt"
    install -Dm644 packaging/linux/bobine.desktop "$out/share/applications/bobine.desktop"
    runHook postInstall
  '';

  passthru = {
    ffmpegLgpl = ffmpegLgpl;
    bloodPackageCache = defaultBloodPackageCache;
  };

  meta = {
    description = "Offline-first desktop media player written in Blood";
    homepage = "https://bobine.dev";
    license = lib.licenses.asl20;
    mainProgram = "bobine";
    platforms = [ "x86_64-linux" ];
  };
}
