#!/usr/bin/env bash
set -euo pipefail

umask 022

export LC_ALL=C
export LANG=C
export TZ=UTC

readonly FFMPEG_VERSION="8.0.1"
readonly FFMPEG_URL="https://ffmpeg.org/releases/ffmpeg-${FFMPEG_VERSION}.tar.xz"
readonly FFMPEG_SHA256="05ee0b03119b45c0bdb4df654b96802e909e0a752f72e4fe3794f487229e5a41"
readonly ARCHIVE_MTIME="2027-01-01 00:00:00 UTC"

script_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
repo_root="$(cd -- "$script_dir/.." && pwd)"

default_version="$(sed -nE 's/^[[:space:]]*version:[[:space:]]*"([^"]+)".*/\1/p' "$repo_root/package.blood" | head -n 1 || true)"
version="${default_version:-0.1.0}"
cpu="x86-64-v3"
ffmpeg_lib_dir="${BOBINE_FFMPEG_LIB_DIR:-/tmp/bobine-ffmpeg-lgpl-prefix/lib}"
wgpu_lib="/usr/local/lib/libwgpu_native.so"
out_dir="dist"
lgpl_source_tarball=""
require_icons=0
work_dir=""

die() {
    printf 'error: %s\n' "$*" >&2
    exit 1
}

log() {
    printf '==> %s\n' "$*"
}

cleanup() {
    if [[ -n "$work_dir" && -d "$work_dir" ]]; then
        rm -rf -- "$work_dir"
    fi
}
trap cleanup EXIT

usage() {
    cat <<'EOF'
Usage: build-release.sh [options]

Builds a self-contained Bobine Linux x86_64 release archive and SHA256SUMS.

Options:
  --version VER                 release version (default: from package.blood)
  --cpu CPU                     BLOOD_CPU target (default: x86-64-v3)
  --ffmpeg-lib-dir DIR          LGPL FFmpeg lib/ directory
                                (default: $BOBINE_FFMPEG_LIB_DIR or /tmp/bobine-ffmpeg-lgpl-prefix/lib)
  --wgpu-lib PATH               path to libwgpu_native.so
                                (default: /usr/local/lib/libwgpu_native.so)
  --out-dir DIR                 output directory (default: dist)
  --include-lgpl-source TARBALL optional verified ffmpeg-8.0.1.tar.xz to copy into --out-dir
  --require-icons               fail if packaging/linux/icons/ is missing or empty
  -h, --help                    show this help
EOF
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        --version)
            [[ $# -ge 2 ]] || die "--version requires a value"
            version="$2"
            shift 2
            ;;
        --cpu)
            [[ $# -ge 2 ]] || die "--cpu requires a value"
            cpu="$2"
            shift 2
            ;;
        --ffmpeg-lib-dir)
            [[ $# -ge 2 ]] || die "--ffmpeg-lib-dir requires a directory"
            ffmpeg_lib_dir="$2"
            shift 2
            ;;
        --wgpu-lib)
            [[ $# -ge 2 ]] || die "--wgpu-lib requires a file path"
            wgpu_lib="$2"
            shift 2
            ;;
        --out-dir)
            [[ $# -ge 2 ]] || die "--out-dir requires a directory"
            out_dir="$2"
            shift 2
            ;;
        --include-lgpl-source)
            [[ $# -ge 2 ]] || die "--include-lgpl-source requires a tarball path"
            lgpl_source_tarball="$2"
            shift 2
            ;;
        --require-icons)
            require_icons=1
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

[[ -n "$version" ]] || die "version must not be empty"
[[ -n "$default_version" ]] || die "could not read package version from $repo_root/package.blood"
if [[ "$version" != "$default_version" ]]; then
    die "--version '$version' does not match package.blood version '$default_version'"
fi
[[ -n "$cpu" ]] || die "cpu must not be empty"
[[ -d "$ffmpeg_lib_dir" ]] || die "FFmpeg library directory not found: $ffmpeg_lib_dir"
[[ -f "$wgpu_lib" ]] || die "libwgpu_native.so not found: $wgpu_lib"

for tool in blood readelf ldd sha256sum tar gzip find sort readlink realpath chmod ln install; do
    command -v "$tool" >/dev/null 2>&1 || die "required tool not found: $tool"
done

real_cc="${BLOOD_CC:-clang}"
command -v "$real_cc" >/dev/null 2>&1 || die "C compiler not found: $real_cc"
real_cc_path="$(command -v "$real_cc")"

blood_bin_real="$(readlink -f -- "$(command -v blood)")"
blood_home="$(dirname -- "$blood_bin_real")"
for notice_file in LICENSE THIRD-PARTY-NOTICES.md UNICODE-LICENSE.txt; do
    [[ -f "$blood_home/$notice_file" ]] ||
        die "missing Blood upstream notice file: $blood_home/$notice_file"
done

if [[ -n "$lgpl_source_tarball" ]]; then
    [[ -f "$lgpl_source_tarball" ]] || die "LGPL source tarball not found: $lgpl_source_tarball"
    printf '%s  %s\n' "$FFMPEG_SHA256" "$lgpl_source_tarball" | sha256sum -c --status - ||
        die "LGPL source tarball SHA-256 mismatch: $lgpl_source_tarball"
fi

out_dir="$(realpath -m -- "$out_dir")"
ffmpeg_lib_dir="$(realpath -m -- "$ffmpeg_lib_dir")"
wgpu_lib="$(realpath -m -- "$wgpu_lib")"

mkdir -p -- "$out_dir"
work_dir="$(mktemp -d "${TMPDIR:-/tmp}/bobine-release.XXXXXX")"

package_dir="bobine-${version}-linux-x86_64"
stage_root="$work_dir/$package_dir"
archive_name="${package_dir}.tar.gz"
archive_path="$out_dir/$archive_name"

mkdir -p \
    "$stage_root" \
    "$stage_root/bin" \
    "$stage_root/lib" \
    "$stage_root/share" \
    "$stage_root/share/applications" \
    "$stage_root/share/licenses" \
    "$stage_root/share/licenses/bobine" \
    "$stage_root/share/licenses/bobine/blood" \
    "$stage_root/lgpl-source"

# Stage libwgpu_native.so under its canonical linker name before linking so
# --wgpu-lib works even when the input is a cross-directory or versioned symlink.
install -m 0755 -- "$wgpu_lib" "$stage_root/lib/libwgpu_native.so"
wgpu_link_dir="$stage_root/lib"

cc_wrapper="$work_dir/bobine-clang"
{
    printf '#!/usr/bin/env bash\n'
    printf 'set -euo pipefail\n'
    printf 'readonly REAL_CC=%q\n' "$real_cc_path"
    printf 'readonly WGPU_LIB_DIR=%q\n' "$wgpu_link_dir"
    cat <<'EOF'
args=()
is_link=1
has_origin_rpath=0
i=0
argv=("$@")
argc="${#argv[@]}"

rewrite_rpath_list() {
    local input="$1"
    local IFS=':'
    local -a parts=()
    local -a out=()
    local p=""
    local seen_origin=0
    local entry=""
    local already=0

    read -r -a parts <<< "$input"
    for p in "${parts[@]+"${parts[@]}"}"; do
        if [[ "$p" == "/usr/local/lib" || "$p" == "/usr/local/lib/" ]]; then
            p='$ORIGIN/../lib'
        fi
        if [[ "$p" == '$ORIGIN/../lib' ]]; then
            if (( seen_origin )); then
                continue
            fi
            seen_origin=1
        fi
        already=0
        for entry in "${out[@]+"${out[@]}"}"; do
            if [[ "$entry" == "$p" ]]; then
                already=1
                break
            fi
        done
        if (( ! already )) && [[ -n "$p" ]]; then
            out+=("$p")
        fi
    done

    local result=""
    for p in "${out[@]+"${out[@]}"}"; do
        if [[ -z "$result" ]]; then
            result="$p"
        else
            result="${result}:${p}"
        fi
    done
    printf '%s' "$result"
}

note_origin_rpath() {
    if [[ ":$1:" == *':$ORIGIN/../lib:'* ]]; then
        has_origin_rpath=1
    fi
}

while (( i < argc )); do
    arg="${argv[$i]}"
    case "$arg" in
        -c | -S | -E | -M | -MM | -v | --version | -print-prog-name=* | -###)
            is_link=0
            args+=("$arg")
            ;;
        -L/usr/local/lib | -L/usr/local/lib/)
            args+=("-L${WGPU_LIB_DIR}")
            ;;
        -L)
            if (( i + 1 < argc )) && [[ "${argv[$((i + 1))]}" == "/usr/local/lib" || "${argv[$((i + 1))]}" == "/usr/local/lib/" ]]; then
                args+=("-L" "$WGPU_LIB_DIR")
                i=$((i + 1))
            else
                args+=("$arg")
            fi
            ;;
        -Wl,-rpath,*)
            rewritten="$(rewrite_rpath_list "${arg#-Wl,-rpath,}")"
            note_origin_rpath "$rewritten"
            args+=("-Wl,-rpath,${rewritten}")
            ;;
        -Wl,-rpath=*)
            rewritten="$(rewrite_rpath_list "${arg#-Wl,-rpath=}")"
            note_origin_rpath "$rewritten"
            args+=("-Wl,-rpath=${rewritten}")
            ;;
        -Wl,-rpath)
            if (( i + 1 < argc )) && [[ "${argv[$((i + 1))]}" == -Wl,* ]]; then
                next_val="${argv[$((i + 1))]}"
                rewritten="$(rewrite_rpath_list "${next_val#-Wl,}")"
                note_origin_rpath "$rewritten"
                args+=("-Wl,-rpath" "-Wl,${rewritten}")
                i=$((i + 1))
            else
                args+=("$arg")
            fi
            ;;
        -Xlinker)
            if (( i + 3 < argc )) && [[ "${argv[$((i + 1))]}" == "-rpath" && "${argv[$((i + 2))]}" == "-Xlinker" ]]; then
                rewritten="$(rewrite_rpath_list "${argv[$((i + 3))]}")"
                note_origin_rpath "$rewritten"
                args+=("-Xlinker" "-rpath" "-Xlinker" "$rewritten")
                i=$((i + 3))
            elif (( i + 1 < argc )) && [[ "${argv[$((i + 1))]}" == -rpath=* ]]; then
                next_val="${argv[$((i + 1))]}"
                rewritten="$(rewrite_rpath_list "${next_val#-rpath=}")"
                note_origin_rpath "$rewritten"
                args+=("-Xlinker" "-rpath=${rewritten}")
                i=$((i + 1))
            else
                args+=("$arg")
            fi
            ;;
        -rpath)
            if (( i + 1 < argc )); then
                rewritten="$(rewrite_rpath_list "${argv[$((i + 1))]}")"
                note_origin_rpath "$rewritten"
                args+=("-rpath" "$rewritten")
                i=$((i + 1))
            else
                args+=("$arg")
            fi
            ;;
        -rpath=*)
            rewritten="$(rewrite_rpath_list "${arg#-rpath=}")"
            note_origin_rpath "$rewritten"
            args+=("-rpath=${rewritten}")
            ;;
        *)
            args+=("$arg")
            ;;
    esac
    i=$((i + 1))
done

if (( is_link )); then
    # Search the caller-supplied --wgpu-lib directory first even if /usr/local/lib is absent.
    args=("-L${WGPU_LIB_DIR}" "${args[@]}")
    if (( ! has_origin_rpath )); then
        args+=('-Wl,-rpath,$ORIGIN/../lib')
    fi
fi

exec "$REAL_CC" "${args[@]}"
EOF
} > "$cc_wrapper"
chmod 0755 "$cc_wrapper"

log "building bobine ${version} (BLOOD_CPU=${cpu}, --opt 3 --lto thin)"
(
    cd "$repo_root"
    BLOOD_CPU="$cpu" \
    BLOOD_CC="$cc_wrapper" \
    BOBINE_FFMPEG_LIB_DIR="$ffmpeg_lib_dir" \
    blood build --opt 3 --lto thin -o "$stage_root/bin/bobine"
)

[[ -x "$stage_root/bin/bobine" ]] || die "expected built binary at $stage_root/bin/bobine"
chmod 0755 "$stage_root/bin/bobine"

check_exact_runpath() {
    local target="$1"
    local dyn
    local line
    local -a runpath_lines=()
    dyn="$(readelf -d "$target")" || die "readelf failed on $target"
    while IFS= read -r line; do
        if [[ "$line" == *"(RPATH)"* ]]; then
            die "$target must use DT_RUNPATH, not DT_RPATH: $line"
        fi
        if [[ "$line" == *"(RUNPATH)"* ]]; then
            runpath_lines+=("$line")
        fi
    done <<< "$dyn"
    if (( ${#runpath_lines[@]} != 1 )); then
        die "$target must have exactly one DT_RUNPATH entry, found ${#runpath_lines[@]}"
    fi
    if [[ "${runpath_lines[0]}" != *"Library runpath: [\$ORIGIN/../lib]" ]]; then
        die "$target DT_RUNPATH must be exactly [\$ORIGIN/../lib], got: ${runpath_lines[0]}"
    fi
}

check_no_bad_lib_rpath() {
    local target="$1"
    local dyn
    local line
    dyn="$(readelf -d "$target")" || die "readelf failed on $target"
    while IFS= read -r line; do
        if [[ "$line" == *"(RPATH)"* ]]; then
            die "$target must not set DT_RPATH: $line"
        fi
        if [[ "$line" == *"(RUNPATH)"* ]]; then
            if [[ "$line" != *"Library runpath: [\$ORIGIN]" ]]; then
                die "$target has unexpected DT_RUNPATH: $line"
            fi
        fi
    done <<< "$dyn"
}

is_allowed_soname() {
    local role="$1"
    local soname="$2"

    # Never allow GPL/unwanted libraries in any shipped ELF.
    case "$soname" in
        libSDL* | libreadline* | libx264* | libx265* | libfdk-aac* | libxvidcore* | \
        libpostproc* | libavformat* | libavfilter* | libswscale* | libswresample*)
            return 1
            ;;
    esac

    case "$role" in
        bobine)
            # bin/bobine must never link or transitively pull in FFmpeg libraries.
            case "$soname" in
                libavcodec* | libavutil*) return 1 ;;
                # Kernel vDSO, glibc, dynamic linker, and libgcc runtime (LGPL/GPL-runtime-exception)
                linux-vdso.so.1 | ld-linux-x86-64.so.2 | \
                libc.so.6 | libm.so.6 | libdl.so.2 | libpthread.so.0 | libgcc_s.so.1)
                    return 0 ;;
                # Audio output: alsa-lib (LGPL-2.1-or-later)
                libasound.so.2)
                    return 0 ;;
                # Bundled WebGPU renderer: wgpu-native v29.0.1.1 (MIT OR Apache-2.0)
                libwgpu_native.so)
                    return 0 ;;
                # Wayland / XCB / XKB windowing & input (MIT)
                libwayland-client.so.0 | libffi.so.8 | \
                libxkbcommon.so.0 | libxcb.so.1 | libxcb-randr.so.0 | \
                libXau.so.6 | libXdmcp.so.6)
                    return 0 ;;
                # Font discovery, shaping, and rasterization (MIT / FTL / permissive / LGPL-2.1)
                libharfbuzz.so.0 | libglib-2.0.so.0 | libpcre2-8.so.0 | libgraphite2.so.3 | \
                libfontconfig.so.1 | libexpat.so.1 | \
                libfreetype.so.6 | libz.so.1 | libbz2.so.1.0 | libpng16.so.16 | \
                libbrotlidec.so.1 | libbrotlicommon.so.1)
                    return 0 ;;
                *)
                    return 1 ;;
            esac
            ;;
        wgpu)
            # libwgpu_native.so must never link or transitively pull in FFmpeg libraries.
            case "$soname" in
                libavcodec* | libavutil*) return 1 ;;
                # Kernel vDSO, glibc, dynamic linker, and libgcc runtime
                linux-vdso.so.1 | ld-linux-x86-64.so.2 | \
                libc.so.6 | libm.so.6 | libdl.so.2 | libpthread.so.0 | libgcc_s.so.1)
                    return 0 ;;
                *)
                    return 1 ;;
            esac
            ;;
        avcodec)
            case "$soname" in
                # Bundled FFmpeg utility library (LGPL-2.1-or-later)
                libavutil.so.60)
                    return 0 ;;
                # Kernel vDSO, glibc, and dynamic linker
                linux-vdso.so.1 | ld-linux-x86-64.so.2 | libc.so.6 | libm.so.6)
                    return 0 ;;
                # Software AV1 (BSD-2-Clause) and Opus (BSD-3-Clause)
                libdav1d.so.7 | libopus.so.0)
                    return 0 ;;
                # Optional VA-API / DRM hardware decode (MIT)
                libva.so.2 | libva-drm.so.2 | libdrm.so.2)
                    return 0 ;;
                *)
                    return 1 ;;
            esac
            ;;
        avutil)
            case "$soname" in
                # Kernel vDSO, glibc, and dynamic linker
                linux-vdso.so.1 | ld-linux-x86-64.so.2 | libc.so.6 | libm.so.6)
                    return 0 ;;
                # Optional VA-API / DRM hardware decode (MIT)
                libva.so.2 | libva-drm.so.2 | libdrm.so.2)
                    return 0 ;;
                *)
                    return 1 ;;
            esac
            ;;
        *)
            die "unknown audit role: $role"
            ;;
    esac
}

audit_elf_allowlist() {
    local role="$1"
    local target="$2"
    local lib_search_dir="${3:-}"
    local dyn
    local line
    local needed
    local ldd_out
    local soname
    local needed_count=0

    dyn="$(readelf -d "$target")" || die "readelf failed on $target"
    while IFS= read -r line; do
        [[ "$line" == *"(NEEDED)"* ]] || continue
        if [[ "$line" =~ \(NEEDED\).*Shared[[:space:]]+library:[[:space:]]+\[([^]]+)\] ]]; then
            needed="${BASH_REMATCH[1]}"
        else
            die "$target has unparseable DT_NEEDED entry: $line"
        fi
        needed_count=$((needed_count + 1))
        if ! is_allowed_soname "$role" "$needed"; then
            die "$target has unapproved DT_NEEDED dependency ($role): $needed"
        fi
    done <<< "$dyn"
    (( needed_count > 0 )) || die "$target reported zero DT_NEEDED entries"

    if [[ -n "$lib_search_dir" ]]; then
        ldd_out="$(env -u BOBINE_FFMPEG_LIB_DIR LD_LIBRARY_PATH="$lib_search_dir" ldd "$target")" ||
            die "ldd failed on $target"
    else
        ldd_out="$(env -u LD_LIBRARY_PATH -u BOBINE_FFMPEG_LIB_DIR ldd "$target")" ||
            die "ldd failed on $target"
    fi

    if grep -Fq 'not found' <<< "$ldd_out"; then
        printf '%s\n' "$ldd_out" >&2
        die "unresolved shared library in $target"
    fi

    while IFS= read -r line; do
        [[ -n "${line// /}" ]] || continue
        soname=""
        if [[ "$line" =~ ^[[:space:]]*([^[:space:]]+)[[:space:]]+=\>[[:space:]]+(.+)[[:space:]]+\(0x[0-9a-fA-F]+\)$ ]]; then
            soname="${BASH_REMATCH[1]}"
        elif [[ "$line" =~ ^[[:space:]]*(/[^[:space:]]+)[[:space:]]+\(0x[0-9a-fA-F]+\)$ ]]; then
            soname="${BASH_REMATCH[1]}"
        elif [[ "$line" =~ ^[[:space:]]*([^[:space:]]+)[[:space:]]+\(0x[0-9a-fA-F]+\)$ ]]; then
            soname="${BASH_REMATCH[1]}"
        else
            die "$target has unparseable ldd line: $line"
        fi
        case "$soname" in
            /lib64/ld-linux-x86-64.so.2 | /usr/lib64/ld-linux-x86-64.so.2)
                soname="ld-linux-x86-64.so.2"
                ;;
        esac
        if ! is_allowed_soname "$role" "$soname"; then
            die "$target has unapproved transitive dependency ($role): $soname"
        fi
    done <<< "$ldd_out"
}

stage_ffmpeg_soname() {
    local soname="$1"
    local regex="$2"
    local src_link="$ffmpeg_lib_dir/$soname"
    local target_real
    local target_name

    [[ -e "$src_link" ]] || die "missing approved FFmpeg SONAME: $src_link"
    target_real="$(readlink -f -- "$src_link")"
    [[ -f "$target_real" ]] || die "resolved FFmpeg target is not a regular file: $target_real"
    target_name="$(basename -- "$target_real")"
    if [[ ! "$target_name" =~ $regex ]]; then
        die "unexpected resolved target for $soname: $target_name"
    fi

    install -m 0755 -- "$target_real" "$stage_root/lib/$target_name"
    if [[ "$soname" != "$target_name" ]]; then
        ln -sfn -- "$target_name" "$stage_root/lib/$soname"
    fi
}

log "auditing binary RUNPATH and staging runtime libraries"
check_exact_runpath "$stage_root/bin/bobine"

stage_ffmpeg_soname "libavcodec.so.62" '^libavcodec\.so\.62(\.[0-9]+)*$'
stage_ffmpeg_soname "libavutil.so.60" '^libavutil\.so\.60(\.[0-9]+)*$'

check_no_bad_lib_rpath "$stage_root/lib/libwgpu_native.so"
check_no_bad_lib_rpath "$stage_root/lib/libavcodec.so.62"
check_no_bad_lib_rpath "$stage_root/lib/libavutil.so.60"

audit_elf_allowlist "bobine" "$stage_root/bin/bobine"
audit_elf_allowlist "wgpu" "$stage_root/lib/libwgpu_native.so"
# codec_ffmpeg.c dlopens libavutil.so.60 before libavcodec.so.62, so standalone
# ldd needs the sibling lib dir to resolve libavutil.so.60.
audit_elf_allowlist "avcodec" "$stage_root/lib/libavcodec.so.62" "$stage_root/lib"
audit_elf_allowlist "avutil" "$stage_root/lib/libavutil.so.60"

log "verifying built binary --version matches ${version}"
got_version="$(env -u LD_LIBRARY_PATH -u BOBINE_FFMPEG_LIB_DIR "$stage_root/bin/bobine" --version)"
[[ "$got_version" == "bobine ${version}" ]] ||
    die "built binary --version returned '$got_version', expected 'bobine ${version}'"

log "staging desktop entry, icons, documentation, and licenses"
install -m 0644 -- "$repo_root/packaging/linux/bobine.desktop" "$stage_root/share/applications/bobine.desktop"

icons_dir="$repo_root/packaging/linux/icons"
if [[ -d "$icons_dir" ]] && [[ -n "$(find "$icons_dir" -type f -print -quit)" ]]; then
    mkdir -p -- "$stage_root/share/icons"
    cp -RL --no-preserve=mode -- "$icons_dir/." "$stage_root/share/icons/"
    find "$stage_root/share/icons" -type d -exec chmod 0755 {} +
    find "$stage_root/share/icons" -type f -exec chmod 0644 {} +
elif (( require_icons )); then
    die "--require-icons set but $icons_dir is missing or empty"
fi

install -m 0644 -- "$repo_root/LICENSE" "$stage_root/LICENSE"
install -m 0644 -- "$repo_root/THIRD-PARTY-NOTICES.md" "$stage_root/THIRD-PARTY-NOTICES.md"

for doc in LICENSE THIRD-PARTY-NOTICES.md README.md CHANGELOG.md COMPATIBILITY.md SECURITY.md; do
    install -m 0644 -- "$repo_root/$doc" "$stage_root/share/licenses/bobine/$doc"
done

for notice_file in LICENSE THIRD-PARTY-NOTICES.md UNICODE-LICENSE.txt; do
    install -m 0644 -- "$blood_home/$notice_file" "$stage_root/share/licenses/bobine/blood/$notice_file"
done

while IFS= read -r -d '' copying_file; do
    rel="${copying_file#"$repo_root"/third_party/}"
    if [[ "$rel" == ffmpeg/* ]]; then
        dest="$stage_root/share/licenses/bobine/$(basename -- "$rel")"
    else
        dest="$stage_root/share/licenses/bobine/$rel"
    fi
    install -Dm644 -- "$copying_file" "$dest"
done < <(find "$repo_root/third_party" -type f -name 'COPYING*' -print0 | sort -z)

install -m 0755 -- "$repo_root/scripts/build-ffmpeg-lgpl.sh" "$stage_root/lgpl-source/build-ffmpeg-lgpl.sh"

cat > "$stage_root/lgpl-source/FFMPEG-SOURCE.txt" <<EOF
Bobine ${version} — FFmpeg LGPL corresponding source metadata
===========================================================

Version:      FFmpeg ${FFMPEG_VERSION}
Source URL:   ${FFMPEG_URL}
SHA-256:      ${FFMPEG_SHA256}
License:      LGPL-2.1-or-later (no GPL, nonfree, or version 3 components)
Patches:      none (unmodified upstream release tarball)
Libraries:    libavcodec.so.62, libavutil.so.60 (shared only, loaded via dlopen)
Build script: lgpl-source/build-ffmpeg-lgpl.sh

Configure flags:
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
  --enable-hwaccel=h264_vaapi,hevc_vaapi,vp9_vaapi,av1_vaapi,mjpeg_vaapi
  --enable-decoder=h264,hevc,vp9,av1,libdav1d,mjpeg,aac,mp3,mp3float,vorbis,libopus
  --enable-parser=h264,hevc,vp9,av1,mjpeg,aac,mpegaudio,vorbis,opus
  --enable-bsf=h264_mp4toannexb,hevc_mp4toannexb,aac_adtstoasc
  --enable-pic
  --enable-stripping
  --disable-gpl
  --disable-nonfree
  --disable-version3
  (plus --disable-x86asm if nasm/yasm is absent, and --disable-postproc if supported)

Replacing the shipped libraries:
  1. Build a compatible LGPL-2.1-or-later prefix with:
       ./lgpl-source/build-ffmpeg-lgpl.sh --prefix ./custom-ffmpeg --work-dir ./custom-ffmpeg-src
  2. Replace lib/libavcodec.so.62* and lib/libavutil.so.60*, or test in place with:
       bobine --ffmpeg-lib-dir ./custom-ffmpeg/lib --decode-check <media-file>
       BOBINE_FFMPEG_LIB_DIR=./custom-ffmpeg/lib bobine <media-file>
EOF
chmod 0644 "$stage_root/lgpl-source/FFMPEG-SOURCE.txt"

# Normalize directory modes regardless of caller umask.
find "$stage_root" -type d -exec chmod 0755 {} +

log "creating deterministic archive $archive_path"
rm -f -- "$archive_path"
(
    cd "$work_dir"
    find "$package_dir" -print0 | LC_ALL=C sort -z |
        tar --null --no-recursion --verbatim-files-from --files-from=- \
            --numeric-owner --owner=0 --group=0 \
            --mtime="$ARCHIVE_MTIME" \
            -cf - |
        gzip -9n > "$archive_path"
)

sum_files=("$archive_name")
if [[ -n "$lgpl_source_tarball" ]]; then
    src_name="$(basename -- "$lgpl_source_tarball")"
    if [[ ! "$lgpl_source_tarball" -ef "$out_dir/$src_name" ]]; then
        install -m 0644 -- "$lgpl_source_tarball" "$out_dir/$src_name"
    fi
    sum_files+=("$src_name")
fi

(
    cd "$out_dir"
    sha256sum "${sum_files[@]}" > SHA256SUMS
)

log "built $archive_path"
cat "$out_dir/SHA256SUMS"
