#!/usr/bin/env bash
set -euo pipefail

export LC_ALL=C
export LANG=C

readonly FFMPEG_VERSION="8.0.1"
readonly FFMPEG_TARBALL="ffmpeg-${FFMPEG_VERSION}.tar.xz"
readonly FFMPEG_URL="https://ffmpeg.org/releases/${FFMPEG_TARBALL}"
readonly FFMPEG_SHA256="05ee0b03119b45c0bdb4df654b96802e909e0a752f72e4fe3794f487229e5a41"
readonly SOURCE_MARKER=".bobine-ffmpeg-managed"

work_dir="${TMPDIR:-/tmp}/bobine-ffmpeg-lgpl"
prefix="${TMPDIR:-/tmp}/bobine-ffmpeg-lgpl-prefix"
download_only=0
audit_only=0
verify_headers_dir=""

die() {
    printf 'error: %s\n' "$*" >&2
    exit 1
}

log() {
    printf '==> %s\n' "$*"
}

usage() {
    cat <<'EOF'
Usage: build-ffmpeg-lgpl.sh [options]

Builds the pinned LGPL-2.1+ FFmpeg libraries used by Bobine.

Options:
  --prefix DIR          install prefix (default: $TMPDIR/bobine-ffmpeg-lgpl-prefix)
  --work-dir DIR        download and build directory (default: $TMPDIR/bobine-ffmpeg-lgpl)
  --audit-only PREFIX   audit an installed prefix instead of building
  --verify-headers DIR  verify vendored headers match <prefix>/include byte-for-byte
                        (works with --audit-only or standalone with --prefix)
  --download-only       download and verify the FFmpeg tarball only
  -h, --help            show this help
EOF
}

abspath() {
    realpath -m -- "$1"
}

download_tarball() {
    local tarball="$work_dir/$FFMPEG_TARBALL"
    local partial="$tarball.partial"

    mkdir -p "$work_dir"

    if [[ -f "$tarball" ]]; then
        if printf '%s  %s\n' "$FFMPEG_SHA256" "$tarball" | sha256sum -c --status -; then
            log "using verified $tarball"
            return
        fi
        die "existing $tarball failed SHA-256 verification; remove it and retry"
    fi

    rm -f -- "$partial"
    log "downloading $FFMPEG_URL"
    curl -fsSL --retry 3 --retry-delay 2 -o "$partial" "$FFMPEG_URL"
    if ! printf '%s  %s\n' "$FFMPEG_SHA256" "$partial" | sha256sum -c --status -; then
        rm -f -- "$partial"
        die "SHA-256 mismatch for $FFMPEG_TARBALL"
    fi
    mv -f -- "$partial" "$tarball"
}

audit_config_mak() {
    local config_mak="$1"
    local expected_prefix="$2"
    local component
    local config_line
    local config_prefix
    local prefix_count
    local flag

    [[ -f "$config_mak" ]] || die "missing $config_mak"

    # FFmpeg 8 writes the install path as lowercase `prefix=`; accept PREFIX= too.
    prefix_count="$(grep -cE '^(PREFIX|prefix)=' "$config_mak" || true)"
    [[ "$prefix_count" -eq 1 ]] || die "$config_mak must contain exactly one PREFIX= line"
    config_prefix="$(sed -nE 's/^(PREFIX|prefix)=//p' "$config_mak")"
    [[ -n "$config_prefix" ]] || die "$config_mak has an empty PREFIX="
    [[ "$(abspath "$config_prefix")" == "$expected_prefix" ]] ||
        die "$config_mak PREFIX is $config_prefix, expected $expected_prefix"

    for component in AVCODEC AVUTIL VAAPI; do
        grep -Eq "^[[:space:]]*CONFIG_${component}=yes[[:space:]]*$" "$config_mak" ||
            die "$config_mak does not set CONFIG_${component}=yes"
    done

    for flag in GPL NONFREE VERSION3; do
        if grep -Eq "^[[:space:]]*CONFIG_${flag}=(yes|1)[[:space:]]*$" "$config_mak"; then
            die "$config_mak enables CONFIG_${flag}"
        fi
    done

    config_line="$(grep -m1 -E '^[[:space:]]*FFMPEG_CONFIGURATION=' "$config_mak" || true)"
    [[ -n "$config_line" ]] || die "$config_mak lacks FFMPEG_CONFIGURATION"
    config_line="${config_line#*FFMPEG_CONFIGURATION=}"
    for flag in gpl nonfree version3; do
        if ! grep -Eq -- "(^|[[:space:]'\"])--disable-${flag}([[:space:]'\"]|$)" <<< "$config_line"; then
            die "$config_mak FFMPEG_CONFIGURATION is missing --disable-${flag}"
        fi
    done
}

audit_external_needed() {
    local host_lib_path="$1"
    local ext_soname="$2"
    local visited="${3:- }"
    local is_transitive="${4:-0}"
    local allowed_ext="libc libm libpthread libdl libgcc_s ld-linux-x86-64 libva libdrm"
    if (( is_transitive )); then
        allowed_ext="libc libm libpthread libdl libgcc_s ld-linux-x86-64"
    fi
    local ext_path=""
    local line
    local needed
    local base
    local needed_entries
    local needed_count=0
    local children=()
    local child

    case "$visited" in
        *" $ext_soname "*) return 0 ;;
    esac
    visited="${visited}${ext_soname} "

    # Resolve the linked external shared object and confirm it has zero GPL deps.
    if command -v ldd >/dev/null 2>&1; then
        while IFS= read -r line; do
            if [[ "$line" =~ ^[[:space:]]*([^[:space:]]+)[[:space:]]*=\>[[:space:]]*([^[:space:]]+) ]]; then
                if [[ "${BASH_REMATCH[1]}" == "$ext_soname" ]]; then
                    ext_path="${BASH_REMATCH[2]}"
                    break
                fi
            fi
        done < <(ldd "$host_lib_path" 2>/dev/null || true)
    fi

    if [[ -z "$ext_path" || "$ext_path" == "not" || ! -e "$ext_path" ]]; then
        die "could not resolve linked $ext_soname from $host_lib_path for audit"
    fi

    needed_entries="$(readelf -d "$ext_path")" || die "readelf failed for $ext_path"
    while IFS= read -r line; do
        [[ "$line" == *"(NEEDED)"* ]] || continue
        if [[ "$line" =~ \(NEEDED\).*Shared[[:space:]]+library:[[:space:]]+\[(.+)\] ]]; then
            needed="${BASH_REMATCH[1]}"
        else
            die "$ext_soname has an unparseable NEEDED entry: $line"
        fi
        [[ -n "$needed" ]] || die "$ext_soname has an empty NEEDED library name"
        needed_count=$((needed_count + 1))
        base="${needed%%.so*}"
        if [[ -z "$base" || "$base" == "$needed" ]]; then
            die "$ext_soname links an unexpected library entry: $needed"
        fi
        case " $allowed_ext " in
            *" $base "*) ;;
            *) die "$ext_soname links a disallowed library: $needed" ;;
        esac
        if [[ "$is_transitive" -eq 0 && "$base" == "libdrm" ]]; then
            children+=("$needed")
        fi
    done <<< "$needed_entries"

    (( needed_count > 0 )) || die "$ext_soname has no parsed NEEDED entries"
    for child in "${children[@]}"; do
        audit_external_needed "$ext_path" "$child" "$visited" 1
    done
}

audit_install() {
    local target_prefix="$1"
    local config_mak="$2"
    local libdir="$target_prefix/lib"
    local pc_dir="$libdir/pkgconfig"
    local allowed="libavutil libdav1d libopus libva libva-drm libdrm libc libm libpthread libdl"
    local lib
    local lib_path
    local needed_entries
    local needed_count
    local has_libavutil
    local ext_to_audit
    local ext_soname
    local line
    local needed
    local base
    local pc_prefix
    local expected_prefix

    expected_prefix="$(abspath "$target_prefix")"
    [[ "$expected_prefix" != "/usr" ]] || die "refusing a prefix of /usr"

    audit_config_mak "$config_mak" "$expected_prefix"

    command -v pkg-config >/dev/null 2>&1 || die "pkg-config is required for the audit"
    command -v readelf >/dev/null 2>&1 || die "readelf is required for the audit"

    for lib in libavcodec.so libavutil.so; do
        lib_path="$libdir/$lib"
        [[ -e "$lib_path" ]] || die "missing installed library: $lib_path"

        needed_entries="$(readelf -d "$lib_path")" || die "readelf failed for $lib_path"
        needed_count=0
        has_libavutil=0
        ext_to_audit=()
        while IFS= read -r line; do
            [[ "$line" == *"(NEEDED)"* ]] || continue
            if [[ "$line" =~ \(NEEDED\).*Shared[[:space:]]+library:[[:space:]]+\[(.+)\] ]]; then
                needed="${BASH_REMATCH[1]}"
            else
                die "$lib has an unparseable NEEDED entry: $line"
            fi
            [[ -n "$needed" ]] || die "$lib has an empty NEEDED library name"
            needed_count=$((needed_count + 1))
            if [[ "$needed" == libavutil.so* ]]; then
                has_libavutil=1
            fi
            base="${needed%%.so*}"
            if [[ -z "$base" || "$base" == "$needed" ]]; then
                die "$lib links an unexpected library entry: $needed"
            fi
            case "$base" in
                libdav1d | libopus | libva | libva-drm | libdrm)
                    ext_to_audit+=("$needed")
                    ;;
            esac
            case " $allowed " in
                *" $base "*) ;;
                *) die "$lib links a disallowed library: $needed" ;;
            esac
        done <<< "$needed_entries"

        (( needed_count > 0 )) || die "$lib has no parsed NEEDED entries"
        if [[ "$lib" == "libavcodec.so" && "$has_libavutil" -ne 1 ]]; then
            die "$lib does not list libavutil.so* in its NEEDED entries"
        fi
        for ext_soname in "${ext_to_audit[@]}"; do
            audit_external_needed "$lib_path" "$ext_soname"
        done
    done

    for lib in libavcodec libavutil; do
        pc_prefix="$(PKG_CONFIG_LIBDIR="$pc_dir" PKG_CONFIG_PATH='' \
            pkg-config --variable=prefix "$lib" 2>/dev/null)" ||
            die "pkg-config cannot read $lib from $pc_dir"
        [[ -n "$pc_prefix" ]] || die "pkg-config returned an empty prefix for $lib"
        pc_prefix="$(abspath "$pc_prefix")"
        [[ "$pc_prefix" != "/usr" ]] || die "pkg-config prefix for $lib is /usr"
        [[ "$pc_prefix" == "$expected_prefix" ]] ||
            die "pkg-config prefix for $lib is $pc_prefix, expected $expected_prefix"
    done
}

verify_headers() {
    local headers_dir="$1"
    local target_prefix="$2"
    local include_dir="$target_prefix/include"
    local header_file
    local rel
    local installed
    local count=0

    [[ -d "$headers_dir" ]] || die "header directory does not exist: $headers_dir"
    [[ -d "$include_dir" ]] || die "installed header directory does not exist: $include_dir"

    while IFS= read -r -d '' header_file; do
        rel="${header_file#"$headers_dir"/}"
        installed="$include_dir/$rel"
        if [[ ! -f "$installed" ]]; then
            die "installed FFmpeg header is missing: $installed (expected from $header_file)"
        fi
        if ! cmp -s -- "$header_file" "$installed"; then
            die "FFmpeg header drift: $header_file differs from $installed"
        fi
        count=$((count + 1))
    done < <(find "$headers_dir" -type f -print0 | sort -z)
    (( count > 0 )) || die "no headers found under $headers_dir"
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        --prefix)
            [[ $# -ge 2 ]] || die "--prefix requires a directory"
            prefix="$2"
            shift 2
            ;;
        --work-dir)
            [[ $# -ge 2 ]] || die "--work-dir requires a directory"
            work_dir="$2"
            shift 2
            ;;
        --audit-only)
            [[ $# -ge 2 ]] || die "--audit-only requires a prefix"
            prefix="$2"
            audit_only=1
            shift 2
            ;;
        --verify-headers)
            [[ $# -ge 2 ]] || die "--verify-headers requires a directory"
            verify_headers_dir="$2"
            shift 2
            ;;
        --download-only)
            download_only=1
            shift
            ;;
        -h | --help)
            usage
            exit 0
            ;;
        *)
            die "unknown option: $1"
            ;;
    esac
done

(( download_only && audit_only )) && die "--download-only and --audit-only cannot be combined"
if [[ -n "$verify_headers_dir" ]] && (( download_only )); then
    die "--verify-headers and --download-only cannot be combined"
fi

work_dir="$(abspath "$work_dir")"
[[ "$work_dir" != "/" ]] || die "work directory cannot be /"

if (( ! download_only )); then
    prefix="$(abspath "$prefix")"
    [[ "$prefix" != "/usr" ]] || die "refusing a prefix of /usr"
fi

if [[ -n "$verify_headers_dir" ]]; then
    verify_headers_dir="$(abspath "$verify_headers_dir")"
fi

if (( download_only )); then
    download_tarball
    log "downloaded $work_dir/$FFMPEG_TARBALL"
    exit 0
fi

source_dir="$work_dir/ffmpeg-${FFMPEG_VERSION}"

if (( audit_only )); then
    log "auditing $prefix"
    audit_install "$prefix" "$source_dir/ffbuild/config.mak"
    if [[ -n "$verify_headers_dir" ]]; then
        log "verifying vendored headers against $prefix/include"
        verify_headers "$verify_headers_dir" "$prefix"
        log "headers match $prefix/include"
    fi
    log "audit passed for $prefix"
    exit 0
fi

if [[ -n "$verify_headers_dir" ]]; then
    log "verifying vendored headers against $prefix/include"
    verify_headers "$verify_headers_dir" "$prefix"
    log "headers match $prefix/include"
    exit 0
fi

if [[ -e "$source_dir" || -L "$source_dir" ]]; then
    if [[ ! -f "$source_dir/$SOURCE_MARKER" ]]; then
        die "refusing to delete unmanaged directory $source_dir: missing $SOURCE_MARKER; remove it or choose another --work-dir"
    fi
fi

download_tarball

log "extracting $FFMPEG_TARBALL"
rm -rf -- "$source_dir"
tar -xJf "$work_dir/$FFMPEG_TARBALL" -C "$work_dir"
touch "$source_dir/$SOURCE_MARKER"
[[ -x "$source_dir/configure" ]] || die "missing configure in $source_dir"

configure_args=(
    "--prefix=$prefix"
    --disable-everything
    --disable-autodetect
    --enable-shared
    --disable-static
    --disable-programs
    --disable-doc
    --disable-debug
    --disable-network
    --disable-avdevice
    --disable-avformat
    --disable-avfilter
    --disable-swscale
    --disable-swresample
    --enable-avcodec
    --enable-avutil
    --enable-libdav1d
    --enable-libopus
    --enable-vaapi
    "--enable-hwaccel=h264_vaapi,hevc_vaapi,vp9_vaapi,av1_vaapi,mjpeg_vaapi"
    "--enable-decoder=h264,hevc,vp9,av1,libdav1d,mjpeg,aac,mp3,mp3float,vorbis,libopus"
    "--enable-parser=h264,hevc,vp9,av1,mjpeg,aac,mpegaudio,vorbis,opus"
    "--enable-bsf=h264_mp4toannexb,hevc_mp4toannexb,aac_adtstoasc"
    --enable-pic
    --enable-stripping
    --disable-gpl
    --disable-nonfree
    --disable-version3
)

# FFmpeg 8 dropped libpostproc; keep the explicit disable on releases that still have it.
configure_help="$( (cd "$source_dir" && ./configure --help 2>/dev/null) || true )"
if grep -q -- '--disable-postproc' <<< "$configure_help"; then
    configure_args+=(--disable-postproc)
fi

# Hand-written x86 assembly is optional; skip it when nasm/yasm is unavailable.
if ! command -v nasm >/dev/null 2>&1 && ! command -v yasm >/dev/null 2>&1; then
    configure_args+=(--disable-x86asm)
fi

log "configuring FFmpeg ${FFMPEG_VERSION} (LGPL 2.1+)"
(
    cd "$source_dir"
    ./configure "${configure_args[@]}"
)

audit_config_mak "$source_dir/ffbuild/config.mak" "$prefix"

jobs="${JOBS:-$(nproc)}"
log "building FFmpeg with $jobs job(s)"
make -C "$source_dir" -j"$jobs"
make -C "$source_dir" install

audit_install "$prefix" "$source_dir/ffbuild/config.mak"

log "installed LGPL FFmpeg ${FFMPEG_VERSION} into $prefix"
log "audit passed for $prefix"
