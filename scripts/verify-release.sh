#!/usr/bin/env bash
set -euo pipefail

export LC_ALL=C
export LANG=C

archive=""
checksums=""
fixtures_dir="fixtures"
require_icons=0
allow_no_netns=0
keep_temp=0
work_dir=""
bundled_ffmpeg_backup=""
install_root=""

die() {
    printf 'error: %s\n' "$*" >&2
    exit 1
}

log() {
    printf '==> %s\n' "$*"
}

restore_bundled_ffmpeg() {
    if [[ -n "$bundled_ffmpeg_backup" && -d "$bundled_ffmpeg_backup" && -n "$install_root" && -d "$install_root/lib" ]]; then
        shopt -s nullglob
        local -a backups=("$bundled_ffmpeg_backup"/*)
        shopt -u nullglob
        if (( ${#backups[@]} > 0 )); then
            mv -f -- "${backups[@]}" "$install_root/lib/"
        fi
    fi
}

cleanup() {
    restore_bundled_ffmpeg || true
    if (( ! keep_temp )) && [[ -n "$work_dir" && -d "$work_dir" ]]; then
        rm -rf -- "$work_dir"
    elif (( keep_temp )) && [[ -n "$work_dir" ]]; then
        log "keeping temporary directory: $work_dir"
    fi
}
trap cleanup EXIT

usage() {
    cat <<'EOF'
Usage: verify-release.sh --archive PATH [options]

Audits a Bobine Linux release archive in a clean environment without Blood on
PATH and verifies playback, LGPL library swapping, --private zero-writes, and
upgrade/uninstall profile retention.

Options:
  --archive PATH      path to bobine-<ver>-linux-x86_64.tar.gz (required)
  --checksums PATH    optional SHA256SUMS file to verify the archive against
  --fixtures-dir DIR  fixture directory (default: fixtures)
  --require-icons     fail if share/icons/ is missing or empty
  --allow-no-netns    allow running without unshare -r -n network isolation
  --keep-temp         keep temporary verification directories for inspection
  -h, --help          show this help
EOF
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        --archive)
            [[ $# -ge 2 ]] || die "--archive requires a path"
            archive="$2"
            shift 2
            ;;
        --checksums)
            [[ $# -ge 2 ]] || die "--checksums requires a path"
            checksums="$2"
            shift 2
            ;;
        --fixtures-dir)
            [[ $# -ge 2 ]] || die "--fixtures-dir requires a directory"
            fixtures_dir="$2"
            shift 2
            ;;
        --require-icons)
            require_icons=1
            shift
            ;;
        --allow-no-netns)
            allow_no_netns=1
            shift
            ;;
        --keep-temp)
            keep_temp=1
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

[[ -n "$archive" ]] || die "--archive is required"
[[ -f "$archive" ]] || die "archive not found: $archive"
[[ -d "$fixtures_dir" ]] || die "fixtures directory not found: $fixtures_dir"

archive="$(realpath -- "$archive")"
fixtures_dir="$(realpath -- "$fixtures_dir")"
archive_base="$(basename -- "$archive")"

if [[ -n "$checksums" ]]; then
    [[ -f "$checksums" ]] || die "checksums file not found: $checksums"
    checksums="$(realpath -- "$checksums")"
    log "verifying SHA-256 checksum for $archive_base"
    checksum_matches="$(
        awk -v target="$archive_base" '
            length($0) >= 66 && substr($0, 65, 2) ~ /^ [ *]$/ {
                name = substr($0, 67)
                if (name == target || name == "./" target) {
                    print substr($0, 1, 64)
                }
            }
        ' "$checksums"
    )"
    if [[ -z "$checksum_matches" ]]; then
        die "no entry for $archive_base in $checksums"
    fi
    mapfile -t matched_shas <<< "$checksum_matches"
    if (( ${#matched_shas[@]} != 1 )); then
        die "expected exactly 1 entry for $archive_base in $checksums, found ${#matched_shas[@]}"
    fi
    expected_sha="${matched_shas[0]}"
    actual_sha="$(sha256sum -- "$archive" | awk '{print $1}')"
    [[ "$expected_sha" == "$actual_sha" ]] ||
        die "SHA-256 mismatch for $archive_base: expected $expected_sha, got $actual_sha"
fi

for tool in tar gzip readelf ldd desktop-file-validate sha256sum python3 find sort grep awk env realpath readlink mv; do
    command -v "$tool" >/dev/null 2>&1 || die "required tool not found: $tool"
done

work_dir="$(mktemp -d "${TMPDIR:-/tmp}/bobine-verify.XXXXXX")"
unpack_dir="$work_dir/unpack-1"
mkdir -p -- "$unpack_dir"

log "unpacking $archive_base"
tar -xzf "$archive" -C "$unpack_dir"

shopt -s nullglob
top_entries=("$unpack_dir"/*)
shopt -u nullglob
(( ${#top_entries[@]} == 1 )) && [[ -d "${top_entries[0]}" ]] ||
    die "archive must contain exactly one top-level directory"

install_root="${top_entries[0]}"
install_dir_name="$(basename -- "$install_root")"
expected_version=""
if [[ "$install_dir_name" =~ ^bobine-(.+)-linux-x86_64$ ]]; then
    expected_version="${BASH_REMATCH[1]}"
else
    die "unexpected archive root directory name: $install_dir_name"
fi

# Build a restricted PATH that deliberately excludes Blood and user tool dirs.
clean_bin="$work_dir/clean-bin"
mkdir -p -- "$clean_bin"
for sys_tool in env sh basename dirname readlink realpath cat grep sed awk mktemp cp rm mkdir head tail tr wc sha256sum cmp ls find unshare; do
    if tool_path="$(command -v "$sys_tool" 2>/dev/null)"; then
        ln -sf -- "$tool_path" "$clean_bin/$sys_tool"
    fi
done
if env -i PATH="$clean_bin" sh -c 'command -v blood >/dev/null 2>&1'; then
    die "clean PATH unexpectedly exposes blood"
fi

bobine_bin="$install_root/bin/bobine"
install_lib_real="$(realpath -- "$install_root/lib")"
[[ -x "$bobine_bin" ]] || die "missing executable: $bobine_bin"

log "auditing lib/ inventory"
audit_lib_inventory() {
    local lib_dir="$1"
    local lib_real
    local req
    local resolved
    local base
    local -A allowed_entries=()
    local entry
    local entry_name

    lib_real="$(realpath -- "$lib_dir")"
    for req in libwgpu_native.so libavcodec.so.62 libavutil.so.60; do
        [[ -e "$lib_dir/$req" ]] || die "missing bundled library: $lib_dir/$req"
        resolved="$(realpath -- "$lib_dir/$req")"
        [[ -f "$resolved" ]] || die "bundled library does not resolve to regular file: $req -> $resolved"
        if [[ "$(dirname -- "$resolved")" != "$lib_real" ]]; then
            die "bundled library symlink escapes lib/: $req -> $resolved"
        fi
        base="$(basename -- "$resolved")"
        case "$req" in
            libwgpu_native.so)
                [[ "$base" =~ ^libwgpu_native\.so(\.[0-9]+)*$ ]] ||
                    die "unexpected target for $req: $base"
                ;;
            libavcodec.so.62)
                [[ "$base" =~ ^libavcodec\.so\.62(\.[0-9]+)*$ ]] ||
                    die "unexpected target for $req: $base"
                ;;
            libavutil.so.60)
                [[ "$base" =~ ^libavutil\.so\.60(\.[0-9]+)*$ ]] ||
                    die "unexpected target for $req: $base"
                ;;
        esac
        allowed_entries["$req"]=1
        allowed_entries["$base"]=1
    done

    while IFS= read -r -d '' entry; do
        entry_name="$(basename -- "$entry")"
        if [[ -z "${allowed_entries[$entry_name]:-}" ]]; then
            die "unexpected file in lib/: $entry_name"
        fi
    done < <(find "$lib_dir" -mindepth 1 -maxdepth 1 -print0)
}

audit_lib_inventory "$install_root/lib"

log "auditing RUNPATH and full dependency allowlist"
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
    local resolved
    local wgpu_resolved=""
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
        # codec_ffmpeg.c dlopens libavutil.so.60 before libavcodec.so.62, so standalone
        # ldd needs the sibling lib dir to resolve libavutil.so.60.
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
        resolved=""
        if [[ "$line" =~ ^[[:space:]]*([^[:space:]]+)[[:space:]]+=\>[[:space:]]+(.+)[[:space:]]+\(0x[0-9a-fA-F]+\)$ ]]; then
            soname="${BASH_REMATCH[1]}"
            resolved="${BASH_REMATCH[2]}"
        elif [[ "$line" =~ ^[[:space:]]*(/[^[:space:]]+)[[:space:]]+\(0x[0-9a-fA-F]+\)$ ]]; then
            soname="${BASH_REMATCH[1]}"
            resolved="${BASH_REMATCH[1]}"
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
        if [[ "$role" == "bobine" && "$soname" == "libwgpu_native.so" ]]; then
            wgpu_resolved="$resolved"
        fi
    done <<< "$ldd_out"

    if [[ "$role" == "bobine" ]]; then
        [[ -n "$wgpu_resolved" ]] || die "ldd did not resolve libwgpu_native.so for bin/bobine"
        wgpu_resolved="$(realpath -- "$wgpu_resolved")"
        if [[ "$wgpu_resolved" != "$install_lib_real/"* ]]; then
            die "bin/bobine resolved libwgpu_native.so outside install lib dir: $wgpu_resolved"
        fi
    fi
}

check_exact_runpath "$bobine_bin"
check_no_bad_lib_rpath "$install_root/lib/libwgpu_native.so"
check_no_bad_lib_rpath "$install_root/lib/libavcodec.so.62"
check_no_bad_lib_rpath "$install_root/lib/libavutil.so.60"

audit_elf_allowlist "bobine" "$bobine_bin"
audit_elf_allowlist "wgpu" "$install_root/lib/libwgpu_native.so"
audit_elf_allowlist "avcodec" "$install_root/lib/libavcodec.so.62" "$install_root/lib"
audit_elf_allowlist "avutil" "$install_root/lib/libavutil.so.60"

log "validating desktop entry, licenses, and lgpl-source metadata"
desktop_file="$install_root/share/applications/bobine.desktop"
[[ -f "$desktop_file" ]] || die "missing desktop entry: $desktop_file"
desktop-file-validate "$desktop_file"

if (( require_icons )); then
    [[ -d "$install_root/share/icons" ]] && [[ -n "$(find "$install_root/share/icons" -type f -print -quit)" ]] ||
        die "--require-icons set but share/icons/ is missing or empty"
fi

for req_file in \
    LICENSE \
    THIRD-PARTY-NOTICES.md \
    share/licenses/bobine/COPYING.LGPLv2.1 \
    share/licenses/bobine/blood/LICENSE \
    share/licenses/bobine/blood/THIRD-PARTY-NOTICES.md \
    share/licenses/bobine/blood/UNICODE-LICENSE.txt \
    share/licenses/bobine/dav1d/COPYING \
    share/licenses/bobine/opus/COPYING \
    share/licenses/bobine/libva/COPYING \
    share/licenses/bobine/libdrm/COPYING \
    lgpl-source/build-ffmpeg-lgpl.sh \
    lgpl-source/FFMPEG-SOURCE.txt; do
    [[ -f "$install_root/$req_file" ]] || die "missing required release file: $req_file"
done

grep -Fq "MIT License" "$install_root/THIRD-PARTY-NOTICES.md" ||
    die "THIRD-PARTY-NOTICES.md is missing MIT License notice"
grep -Fq "Permission is hereby granted, free of charge" "$install_root/THIRD-PARTY-NOTICES.md" ||
    die "THIRD-PARTY-NOTICES.md is missing MIT License text"
grep -Fq "LGPL-2.1" "$install_root/THIRD-PARTY-NOTICES.md" ||
    die "THIRD-PARTY-NOTICES.md is missing LGPL-2.1 notice"
grep -Fq "GNU LESSER GENERAL PUBLIC LICENSE" "$install_root/share/licenses/bobine/COPYING.LGPLv2.1" ||
    die "COPYING.LGPLv2.1 does not contain LGPL-2.1 text"

net_prefix=()
if unshare -r -n true >/dev/null 2>&1; then
    log "network namespace isolation enabled (unshare -r -n)"
    net_prefix=(unshare -r -n)
elif (( allow_no_netns )); then
    log "warning: unshare -r -n unavailable; bypassing due to --allow-no-netns"
else
    die "network namespace isolation (unshare -r -n) is required; pass --allow-no-netns to override"
fi

fake_home="$work_dir/home"
xdg_config="$work_dir/xdg-config"
xdg_data="$work_dir/xdg-data"
mkdir -p -- "$fake_home" "$xdg_config" "$xdg_data"

build_clean_env() {
    env_args=(
        PATH="$clean_bin"
        HOME="$fake_home"
        XDG_CONFIG_HOME="$xdg_config"
        XDG_DATA_HOME="$xdg_data"
    )
    if [[ -n "${XDG_RUNTIME_DIR:-}" ]]; then
        env_args+=(XDG_RUNTIME_DIR="$XDG_RUNTIME_DIR")
    fi
    if [[ -n "${VK_ICD_FILENAMES:-}" ]]; then
        env_args+=(VK_ICD_FILENAMES="$VK_ICD_FILENAMES")
    fi
    if [[ -n "${VK_DRIVER_FILES:-}" ]]; then
        env_args+=(VK_DRIVER_FILES="$VK_DRIVER_FILES")
    fi
}

run_clean() {
    local -a env_args=()
    build_clean_env
    env -i "${env_args[@]}" "$@"
}

run_offline() {
    local -a env_args=()
    build_clean_env
    if (( ${#net_prefix[@]} > 0 )); then
        "${net_prefix[@]}" env -i "${env_args[@]}" "$@"
    else
        env -i "${env_args[@]}" "$@"
    fi
}

log "checking --version and --pattern-check under clean PATH"
got_version="$(run_clean "$bobine_bin" --version)"
[[ "$got_version" == "bobine ${expected_version}" ]] ||
    die "unexpected --version output: '$got_version' (expected 'bobine ${expected_version}')"

run_offline "$bobine_bin" --pattern-check

log "running --decode-check on all valid media fixtures in $fixtures_dir"
required_fixtures=(
    multi-audio-mixed-sr.mp4
    multi-language.mkv
    reference-16bit-mono.flac
    reference-16bit-stereo.flac
    reference-24bit-mono.flac
    reference-24bit-stereo.flac
    reference-av1-opus.webm
    reference-cbr32-untagged.mp3
    reference-cbr32.mp3
    reference-ffv1-pcm.mkv
    reference-h264-aac-ass.mkv
    reference-h264-aac.mkv
    reference-h264-aac.mp4
    reference-hevc-aac.mkv
    reference-mjpeg-pcm.avi
    reference-pcm16-stereo.wav
    reference-pcm24-mono.wav
    reference-stereo.mp3
    reference-stereo.ogg
    reference-stereo.opus
    reference-vorbis-q9.ogg
    reference-vp9-opus.webm
    reference-vp9-opus25.webm
    rotated-90-vfr.mp4
    silent-h264.mp4
    tail15dual.mp4
)
for req_fixture in "${required_fixtures[@]}"; do
    [[ -f "$fixtures_dir/$req_fixture" && ! -L "$fixtures_dir/$req_fixture" ]] ||
        die "missing required regular media fixture: $fixtures_dir/$req_fixture"
done

media_fixtures=()
while IFS= read -r -d '' fixture_path; do
    case "$fixture_path" in
        *.srt | *.vtt | *.ass | *.txt) continue ;;
    esac
    media_fixtures+=("$fixture_path")
done < <(find "$fixtures_dir" -maxdepth 1 -type f -print0 | LC_ALL=C sort -z)

(( ${#media_fixtures[@]} >= ${#required_fixtures[@]} )) ||
    die "expected at least ${#required_fixtures[@]} valid media fixtures in $fixtures_dir, found ${#media_fixtures[@]}"

ffmpeg_count=0
pure_blood_count=0
for fix_path in "${media_fixtures[@]}"; do
    fix_name="$(basename -- "$fix_path")"
    out="$(run_offline "$bobine_bin" --decode-check "$fix_path")"
    if grep -Fq 'decoder=pure-blood' <<< "$out"; then
        pure_blood_count=$((pure_blood_count + 1))
    else
        grep -Fq "avcodec_path=${install_lib_real}/" <<< "$out" ||
            die "$fix_name did not load libavcodec from $install_lib_real: $out"
        grep -Fq "avutil_path=${install_lib_real}/" <<< "$out" ||
            die "$fix_name did not load libavutil from $install_lib_real: $out"
        grep -Fq 'avcodec_license="LGPL version 2.1 or later"' <<< "$out" ||
            die "$fix_name did not report LGPL version 2.1 or later: $out"
        ffmpeg_count=$((ffmpeg_count + 1))
    fi
done
log "decoded ${#media_fixtures[@]} fixtures (${ffmpeg_count} FFmpeg, ${pure_blood_count} pure-Blood)"

log "verifying /usr/lib FFmpeg rejection (exit 1 + LGPL/path diagnostic)"
usr_lib_stderr="$work_dir/usr-lib.stderr"
usr_lib_rc=0
run_offline "$bobine_bin" --decode-check "$fixtures_dir/reference-h264-aac.mkv" --ffmpeg-lib-dir /usr/lib >/dev/null 2>"$usr_lib_stderr" || usr_lib_rc=$?
(( usr_lib_rc == 1 )) ||
    die "expected --ffmpeg-lib-dir /usr/lib to exit 1, got $usr_lib_rc (stderr: $(cat "$usr_lib_stderr"))"
if ! grep -Eqi 'LGPL|runtime path|disallowed|system' "$usr_lib_stderr"; then
    die "--ffmpeg-lib-dir /usr/lib stderr missing LGPL/system-path diagnostic: $(cat "$usr_lib_stderr")"
fi

log "verifying LGPL library swap with bundled FFmpeg removed"
swap_dir="$work_dir/ffmpeg-swap/lib"
bundled_ffmpeg_backup="$work_dir/bundled-ffmpeg-backup"
mkdir -p -- "$swap_dir" "$bundled_ffmpeg_backup"
shopt -s nullglob
bundled_ffmpeg_files=("$install_root/lib"/libavcodec.so.62* "$install_root/lib"/libavutil.so.60*)
shopt -u nullglob
(( ${#bundled_ffmpeg_files[@]} >= 2 )) || die "expected bundled FFmpeg libraries to move for swap test"
cp -a -- "${bundled_ffmpeg_files[@]}" "$swap_dir/"
mv -- "${bundled_ffmpeg_files[@]}" "$bundled_ffmpeg_backup/"
swap_real="$(realpath -- "$swap_dir")"

no_ffmpeg_stderr="$work_dir/no-ffmpeg.stderr"
no_ffmpeg_rc=0
run_offline "$bobine_bin" --decode-check "$fixtures_dir/reference-h264-aac.mkv" >/dev/null 2>"$no_ffmpeg_stderr" || no_ffmpeg_rc=$?
(( no_ffmpeg_rc == 1 )) ||
    die "expected missing-FFmpeg decode to exit 1, got $no_ffmpeg_rc (stderr: $(cat "$no_ffmpeg_stderr"))"
grep -Fq "FFmpeg libraries are not available" "$no_ffmpeg_stderr" ||
    die "missing-FFmpeg stderr lacked expected diagnostic: $(cat "$no_ffmpeg_stderr")"

swap_flag_out="$(run_offline "$bobine_bin" --ffmpeg-lib-dir "$swap_real" --decode-check "$fixtures_dir/reference-h264-aac.mkv")"
grep -Fq "avcodec_path=${swap_real}/" <<< "$swap_flag_out" ||
    die "swap (--ffmpeg-lib-dir) did not load libavcodec from $swap_real: $swap_flag_out"
grep -Fq "avutil_path=${swap_real}/" <<< "$swap_flag_out" ||
    die "swap (--ffmpeg-lib-dir) did not load libavutil from $swap_real: $swap_flag_out"

local_swap_env=(
    PATH="$clean_bin"
    HOME="$fake_home"
    XDG_CONFIG_HOME="$xdg_config"
    XDG_DATA_HOME="$xdg_data"
    BOBINE_FFMPEG_LIB_DIR="$swap_real"
)
if [[ -n "${XDG_RUNTIME_DIR:-}" ]]; then
    local_swap_env+=(XDG_RUNTIME_DIR="$XDG_RUNTIME_DIR")
fi
if [[ -n "${VK_ICD_FILENAMES:-}" ]]; then
    local_swap_env+=(VK_ICD_FILENAMES="$VK_ICD_FILENAMES")
fi
if [[ -n "${VK_DRIVER_FILES:-}" ]]; then
    local_swap_env+=(VK_DRIVER_FILES="$VK_DRIVER_FILES")
fi
if (( ${#net_prefix[@]} > 0 )); then
    swap_env_out="$("${net_prefix[@]}" env -i "${local_swap_env[@]}" "$bobine_bin" --decode-check "$fixtures_dir/reference-h264-aac.mp4")"
else
    swap_env_out="$(env -i "${local_swap_env[@]}" "$bobine_bin" --decode-check "$fixtures_dir/reference-h264-aac.mp4")"
fi
grep -Fq "avcodec_path=${swap_real}/" <<< "$swap_env_out" ||
    die "swap (BOBINE_FFMPEG_LIB_DIR) did not load libavcodec from $swap_real: $swap_env_out"
grep -Fq "avutil_path=${swap_real}/" <<< "$swap_env_out" ||
    die "swap (BOBINE_FFMPEG_LIB_DIR) did not load libavutil from $swap_real: $swap_env_out"

restore_bundled_ffmpeg
for req in libavcodec.so.62 libavutil.so.60; do
    [[ -e "$install_root/lib/$req" ]] || die "failed to restore bundled library: $install_root/lib/$req"
done

log "verifying privacy (--private zero writes and filename redaction), uninstall, and upgrade retention"
run_offline "$bobine_bin" --headless --duration-ms 900 --report "$fixtures_dir/reference-h264-aac.mkv" >/dev/null

prefs_path="$xdg_config/bobine/prefs.toml"
db_path="$xdg_data/bobine/bobine.sqlite"
[[ -f "$db_path" ]] || die "expected database at $db_path after normal playback"

check_resume_row() {
    local target_db="$1"
    local needle="$2"
    python3 - "$target_db" "$needle" <<'PY'
import sqlite3
import sys

db_path, needle = sys.argv[1], sys.argv[2]
conn = sqlite3.connect(db_path)
try:
    rows = conn.execute("SELECT file_key, position_ns FROM resume_points").fetchall()
finally:
    conn.close()
needle_bytes = needle.encode("utf-8")
found = False
for file_key, pos_ns in rows:
    raw = bytes(file_key) if isinstance(file_key, (bytes, bytearray, memoryview)) else str(file_key).encode("utf-8")
    if needle_bytes in raw:
        found = True
        break
if not found:
    sys.stderr.write(f"missing resume_points row containing {needle!r}; got {len(rows)} row(s)\n")
    sys.exit(1)
PY
}

snapshot_tree() {
    python3 - "$@" <<'PY'
import hashlib
import os
import sys

for root in sys.argv[1:]:
    print(f"ROOT:{os.path.basename(root)}")
    if not os.path.isdir(root):
        continue
    for dirpath, dirnames, filenames in os.walk(root):
        dirnames.sort()
        filenames.sort()
        rel_dir = os.path.relpath(dirpath, root)
        print(f"D:{rel_dir}")
        for name in filenames:
            full = os.path.join(dirpath, name)
            rel = os.path.relpath(full, root)
            st = os.lstat(full)
            h = hashlib.sha256()
            if os.path.islink(full):
                h.update(os.readlink(full).encode("utf-8", errors="surrogateescape"))
                kind = "L"
            else:
                with open(full, "rb") as fh:
                    for chunk in iter(lambda: fh.read(65536), b""):
                        h.update(chunk)
                kind = "F"
            print(f"{kind}:{rel}:{st.st_size}:{h.hexdigest()}")
PY
}

check_resume_row "$db_path" "reference-h264-aac.mkv"

mkdir -p -- "$(dirname -- "$prefs_path")"
printf 'theme = "light"\nmotion = "reduced"\n' > "$prefs_path"

prefs_before="$(sha256sum -- "$prefs_path" | awk '{print $1}')"
tree_before="$(snapshot_tree "$xdg_config" "$xdg_data")"

private_stdout="$work_dir/private.stdout"
private_stderr="$work_dir/private.stderr"
run_offline "$bobine_bin" --headless --private --duration-ms 600 --report "$fixtures_dir/reference-h264-aac.mkv" >"$private_stdout" 2>"$private_stderr"

tree_after="$(snapshot_tree "$xdg_config" "$xdg_data")"
if [[ "$tree_before" != "$tree_after" ]]; then
    diff -u <(printf '%s\n' "$tree_before") <(printf '%s\n' "$tree_after") >&2 || true
    die "--private modified files under XDG_CONFIG_HOME or XDG_DATA_HOME"
fi
if grep -Fq "reference-h264-aac.mkv" "$private_stdout" || grep -Fq "$fixtures_dir" "$private_stdout"; then
    die "--private --report leaked input path in stdout: $(cat "$private_stdout")"
fi
if grep -Fq "reference-h264-aac.mkv" "$private_stderr" || grep -Fq "$fixtures_dir" "$private_stderr"; then
    die "--private --report leaked input path in stderr: $(cat "$private_stderr")"
fi

# Confirm reference-h264-aac.mp4 is not yet recorded before uninstall/reinstall.
if check_resume_row "$db_path" "reference-h264-aac.mp4" 2>/dev/null; then
    die "unexpected pre-existing resume_points row for reference-h264-aac.mp4"
fi

# Simulate uninstall by deleting the entire first install root, then reinstall fresh.
rm -rf -- "$install_root"

unpack_dir_2="$work_dir/unpack-2"
mkdir -p -- "$unpack_dir_2"
tar -xzf "$archive" -C "$unpack_dir_2"
reinstall_root="$unpack_dir_2/$install_dir_name"
reinstall_bin="$reinstall_root/bin/bobine"
[[ -x "$reinstall_bin" ]] || die "missing executable after reinstall: $reinstall_bin"

run_offline "$reinstall_bin" --headless --no-resume --duration-ms 600 --report "$fixtures_dir/reference-h264-aac.mp4" >/dev/null

prefs_reinstall="$(sha256sum -- "$prefs_path" | awk '{print $1}')"
[[ "$prefs_before" == "$prefs_reinstall" ]] || die "prefs.toml changed across uninstall/reinstall"
check_resume_row "$db_path" "reference-h264-aac.mkv"
check_resume_row "$db_path" "reference-h264-aac.mp4"

log "all release verification checks passed for $archive_base"
