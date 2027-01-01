#!/usr/bin/env bash
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$REPO_ROOT"

QUICK=0
SKIP_PROFILE=0
FFMPEG_LIB_DIR="${BOBINE_FFMPEG_LIB_DIR:-}"
PAIRS=""
PAUSED_SECS=60
SUSTAINED_1080_SECS=60
SUSTAINED_4K_SECS=15

while [[ $# -gt 0 ]]; do
    case "$1" in
        --quick)
            QUICK=1
            PAUSED_SECS=5
            SUSTAINED_1080_SECS=5
            SUSTAINED_4K_SECS=3
            shift
            ;;
        --skip-profile)
            SKIP_PROFILE=1
            shift
            ;;
        --ffmpeg-lib-dir)
            FFMPEG_LIB_DIR="${2:?missing directory for --ffmpeg-lib-dir}"
            shift 2
            ;;
        --pairs)
            PAIRS="${2:?missing integer for --pairs}"
            shift 2
            ;;
        -h|--help)
            cat <<'EOF'
Usage: scripts/bench-bobine.sh [options]

Reproduce Bobine's benchmark suite on Linux.

Options:
  --quick                 Run shortened smoke durations (4 pairs, 5s paused, 5s 1080p60, 3s 4K60)
  --skip-profile          Skip `blood profile bobine.main --alloc --heap-live`
  --ffmpeg-lib-dir DIR    Path to LGPL FFmpeg shared library directory (default: $BOBINE_FFMPEG_LIB_DIR)
  --pairs N               Number of alternating paired runs (default: 10, or 4 with --quick)
  -h, --help              Show this help
EOF
            exit 0
            ;;
        *)
            echo "error: unknown option: $1" >&2
            exit 2
            ;;
    esac
done

if [[ -z "$PAIRS" ]]; then
    if [[ $QUICK -eq 1 ]]; then
        PAIRS=4
    else
        PAIRS=10
    fi
fi
if ! [[ "$PAIRS" =~ ^[1-9][0-9]*$ ]]; then
    echo "error: --pairs must be a positive integer (got '$PAIRS')" >&2
    exit 2
fi

for cmd in blood ffmpeg ffprobe python3 tar gzip; do
    if ! command -v "$cmd" >/dev/null 2>&1; then
        echo "error: required command not found: $cmd" >&2
        exit 1
    fi
done

if [[ -n "$FFMPEG_LIB_DIR" ]]; then
    export BOBINE_FFMPEG_LIB_DIR="$FFMPEG_LIB_DIR"
fi

HAVE_MPV=0
HAVE_VLC=0
command -v mpv >/dev/null 2>&1 && HAVE_MPV=1
command -v vlc >/dev/null 2>&1 && HAVE_VLC=1

WORKDIR="$(mktemp -d "${TMPDIR:-/tmp}/bobine-bench.XXXXXX")"
cleanup() {
    rm -rf "$WORKDIR"
}
trap cleanup EXIT

section() {
    printf '\n=== %s ===\n' "$1"
}

section "Machine configuration"
printf 'date_utc=%s\n' "$(date -u +%Y-%m-%dT%H:%M:%SZ)"
printf 'git_commit=%s\n' "$(git rev-parse HEAD)"
printf 'git_branch=%s\n' "$(git rev-parse --abbrev-ref HEAD)"
printf 'git_dirty=%s\n' "$(git status --porcelain | wc -l | tr -d ' ')"
printf 'mode=%s pairs=%d paused_s=%d sustained_1080p_s=%d sustained_4k_s=%d\n' \
    "$([[ $QUICK -eq 1 ]] && echo quick || echo full)" \
    "$PAIRS" "$PAUSED_SECS" "$SUSTAINED_1080_SECS" "$SUSTAINED_4K_SECS"
printf 'build_flags=blood build --opt 3 --lto thin\n'
printf 'kernel=%s\n' "$(uname -srmo)"
printf 'blood=%s\n' "$(blood --version)"
if command -v clang >/dev/null 2>&1; then
    printf 'clang=%s\n' "$(clang --version | head -n 1)"
fi
printf 'ffmpeg=%s\n' "$(ffmpeg -version | head -n 1)"
if [[ -n "$FFMPEG_LIB_DIR" ]]; then
    printf 'bobine_ffmpeg_lib_dir=%s\n' "$FFMPEG_LIB_DIR"
else
    printf 'bobine_ffmpeg_lib_dir=unset\n'
fi
if [[ $HAVE_MPV -eq 1 ]]; then
    printf 'mpv=%s\n' "$(mpv --version | head -n 1)"
else
    printf 'mpv=not installed (skipped)\n'
fi
if [[ $HAVE_VLC -eq 1 ]]; then
    printf 'vlc=%s\n' "$(vlc --version 2>/dev/null | head -n 1)"
else
    printf 'vlc=not installed (skipped)\n'
fi
printf 'cpu=%s\n' "$(lscpu | awk -F: '/Model name/ { gsub(/^[ \t]+/, "", $2); print $2; exit }')"
printf 'cpu_count=%s\n' "$(nproc)"
if command -v lspci >/dev/null 2>&1; then
    printf 'gpu=%s\n' "$(lspci | grep -iE 'vga|3d|display' | head -n 1 || echo unknown)"
fi
if command -v vainfo >/dev/null 2>&1; then
    printf 'vaapi_version=%s\n' "$(vainfo 2>&1 | sed -n 's/.*VA-API version:[[:space:]]*//p' | head -n 1 || echo unknown)"
    printf 'vaapi_driver=%s\n' "$(vainfo 2>&1 | sed -n 's/.*Driver version:[[:space:]]*//p' | head -n 1 || echo unknown)"
fi
printf 'ram=%s\n' "$(free -h | awk '/^Mem:/ { print $2 }')"
if command -v hyprctl >/dev/null 2>&1; then
    printf 'display=%s\n' "$(hyprctl monitors 2>/dev/null | awk '/Monitor|@/{printf "%s ", $0} END{print ""}' | sed 's/[ \t]*$//' || echo unknown)"
elif command -v xrandr >/dev/null 2>&1; then
    printf 'display=%s\n' "$(xrandr --current 2>/dev/null | awk '/\*/ { print $1, $2; exit }' || echo unknown)"
fi
printf 'desktop_session=%s / %s\n' "${XDG_SESSION_TYPE:-unset}" "${XDG_CURRENT_DESKTOP:-unset}"
if [[ -r /sys/firmware/acpi/platform_profile ]]; then
    printf 'power_mode=%s\n' "$(cat /sys/firmware/acpi/platform_profile)"
elif [[ -r /sys/devices/system/cpu/cpu0/cpufreq/scaling_governor ]]; then
    printf 'power_mode=%s\n' "$(cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_governor)"
fi
printf 'ssd=%s\n' "$(lsblk -d -n -o NAME,ROTA,SIZE,MODEL 2>/dev/null | awk '$2 == 0 && $1 !~ /^zram/ { print; exit }' || echo unknown)"
if command -v pactl >/dev/null 2>&1; then
    printf 'audio_server=%s\n' "$(pactl info 2>/dev/null | awk -F': ' '/Server Name/ { print $2; exit }' || echo unknown)"
    printf 'audio_sink=%s\n' "$(pactl info 2>/dev/null | awk -F': ' '/Default Sink/ { print $2; exit }' || echo unknown)"
fi
if [[ "$(id -u)" -eq 0 ]]; then
    printf 'cache_state=root (drop_caches available but not invoked automatically)\n'
else
    printf 'cache_state=unprivileged (warm userspace cache after 1 warmup run; cold drop_caches unavailable)\n'
fi

section "Release build and sizes"
BOBINE_BIN="$WORKDIR/bobine"
blood build --opt 3 --lto thin -o "$BOBINE_BIN"
BIN_BYTES="$(stat -c%s "$BOBINE_BIN")"
ASSETS_BYTES=0
if [[ -d "$REPO_ROOT/assets" ]]; then
    ASSETS_BYTES="$(du -sb "$REPO_ROOT/assets" | awk '{ print $1 }')"
fi
STAGE_DIR="$WORKDIR/release-stage"
INSTALL_DIR="$WORKDIR/clean-install"
mkdir -p "$STAGE_DIR" "$INSTALL_DIR"
cp "$BOBINE_BIN" "$STAGE_DIR/bobine"
cp "$BOBINE_BIN" "$INSTALL_DIR/bobine"
[[ -f "$REPO_ROOT/LICENSE" ]] && cp "$REPO_ROOT/LICENSE" "$STAGE_DIR/" && cp "$REPO_ROOT/LICENSE" "$INSTALL_DIR/"
if [[ -d "$REPO_ROOT/assets" ]]; then
    cp -a "$REPO_ROOT/assets" "$STAGE_DIR/"
    cp -a "$REPO_ROOT/assets" "$INSTALL_DIR/"
fi
ARCHIVE_PATH="$WORKDIR/bobine-linux-x86_64.tar.gz"
tar -C "$STAGE_DIR" -cf - . | gzip -9 > "$ARCHIVE_PATH"
ARCHIVE_BYTES="$(stat -c%s "$ARCHIVE_PATH")"

LIBS_BYTES=0
if [[ -n "$FFMPEG_LIB_DIR" && -d "$FFMPEG_LIB_DIR" ]]; then
    mkdir -p "$INSTALL_DIR/lib"
    cp -a "$FFMPEG_LIB_DIR"/libavcodec.so* "$FFMPEG_LIB_DIR"/libavutil.so* "$INSTALL_DIR/lib/"
    LIBS_BYTES="$(du -sbL "$INSTALL_DIR/lib" | awk '{ print $1 }')"
fi
INSTALL_BYTES="$(du -sb "$INSTALL_DIR" | awk '{ print $1 }')"

printf 'binary_bytes=%d (%.2f MiB)\n' "$BIN_BYTES" "$(python3 -c "print($BIN_BYTES/1048576)")"
printf 'assets_bytes=%d (%.2f MiB)\n' "$ASSETS_BYTES" "$(python3 -c "print($ASSETS_BYTES/1048576)")"
printf 'binary_plus_assets_bytes=%d (%.2f MiB)\n' "$((BIN_BYTES + ASSETS_BYTES))" "$(python3 -c "print(($BIN_BYTES+$ASSETS_BYTES)/1048576)")"
printf 'archive_tar_gz_bytes=%d (%.2f MiB)\n' "$ARCHIVE_BYTES" "$(python3 -c "print($ARCHIVE_BYTES/1048576)")"
printf 'lgpl_runtime_libs_bytes=%d (%.2f MiB)\n' "$LIBS_BYTES" "$(python3 -c "print($LIBS_BYTES/1048576)")"
printf 'clean_install_bytes=%d (%.2f MiB)\n' "$INSTALL_BYTES" "$(python3 -c "print($INSTALL_BYTES/1048576)")"

section "Generating temporary indexed 1080p60 and 4K60 H.264/AAC MKV clips"
CLIP_1080_SECS=$((SUSTAINED_1080_SECS + 5))
CLIP_4K_SECS=$((SUSTAINED_4K_SECS + 3))
CLIP_1080="$WORKDIR/bench-1080p60.mkv"
CLIP_4K="$WORKDIR/bench-4k60.mkv"

ffmpeg -hide_banner -loglevel error -y \
    -f lavfi -i "testsrc2=size=1920x1080:rate=60:duration=${CLIP_1080_SECS}" \
    -f lavfi -i "sine=frequency=1000:sample_rate=48000:duration=${CLIP_1080_SECS}" \
    -map 0:v:0 -map 1:a:0 \
    -c:v libx264 -preset ultrafast -crf 26 -pix_fmt yuv420p -g 60 -keyint_min 60 -sc_threshold 0 \
    -c:a aac -b:a 96k -ar 48000 -ac 2 \
    "$CLIP_1080"

ffmpeg -hide_banner -loglevel error -y \
    -f lavfi -i "testsrc2=size=3840x2160:rate=60:duration=${CLIP_4K_SECS}" \
    -f lavfi -i "sine=frequency=1000:sample_rate=48000:duration=${CLIP_4K_SECS}" \
    -map 0:v:0 -map 1:a:0 \
    -c:v libx264 -preset ultrafast -crf 28 -pix_fmt yuv420p -g 60 -keyint_min 60 -sc_threshold 0 \
    -c:a aac -b:a 96k -ar 48000 -ac 2 \
    "$CLIP_4K"

printf 'clip_1080p60=%s bytes=%d dur=%ds\n' "$CLIP_1080" "$(stat -c%s "$CLIP_1080")" "$CLIP_1080_SECS"
printf 'clip_4k60=%s bytes=%d dur=%ds\n' "$CLIP_4K" "$(stat -c%s "$CLIP_4K")" "$CLIP_4K_SECS"

section "Dialogue search (10,000 indexed cues, --release)"
DIALOGUE_OUT="$(blood test playback/study_perf_tests.blood --release --show-output 2>&1)"
printf '%s\n' "$DIALOGUE_OUT"
python3 - "$DIALOGUE_OUT" <<'PY'
import re
import sys

text = sys.argv[1]
found = {}
for m in re.finditer(
    r"dialogue_search_10k:\s+path=(\S+)\s+n=(\d+)\s+min_us=(\d+)\s+med_us=(\d+)\s+worst_us=(\d+)\s+total_allocs=(\d+)\s+total_bytes=(\d+)\s+total_copies=(\d+)",
    text,
):
    path, n_s, min_s, med_s, worst_s, allocs_s, bytes_s, copies_s = m.groups()
    n = int(n_s)
    med = int(med_s)
    allocs = int(allocs_s)
    total_bytes = int(bytes_s)
    copies = int(copies_s)
    found[path] = med
    print(
        f"parsed {path}: n={n} min={min_s}us med={med}us worst={worst_s}us "
        f"allocs={allocs} / {n} ({allocs / n:.2f}) bytes={total_bytes} / {n} ({total_bytes / n:.1f}) "
        f"copies={copies}"
    )

if "study_filter_cues_into" not in found:
    raise SystemExit("error: missing dialogue_search_10k output for study_filter_cues_into")
if found["study_filter_cues_into"] >= 20_000:
    raise SystemExit(
        f"error: study_filter_cues_into median {found['study_filter_cues_into']}us exceeded 20000us budget"
    )
PY

section "Paired launch, warm seek, paused CPU, and sustained playback"
python3 - "$BOBINE_BIN" "$CLIP_1080" "$CLIP_4K" "$WORKDIR" "$PAIRS" "$PAUSED_SECS" "$SUSTAINED_1080_SECS" "$SUSTAINED_4K_SECS" "$HAVE_MPV" "$HAVE_VLC" "$FFMPEG_LIB_DIR" <<'PY'
import json
import os
import re
import select
import socket
import statistics
import subprocess
import sys
import time

(
    bobine_bin,
    clip_1080,
    clip_4k,
    workdir,
    pairs_s,
    paused_s,
    sustained_1080_s,
    sustained_4k_s,
    have_mpv_s,
    have_vlc_s,
    ffmpeg_lib_dir,
) = sys.argv[1:]

pairs = int(pairs_s)
paused_secs = int(paused_s)
sustained_1080 = int(sustained_1080_s)
sustained_4k = int(sustained_4k_s)
have_mpv = int(have_mpv_s) == 1
have_vlc = int(have_vlc_s) == 1

def bobine_cmd(clip, hwdec, extra):
    cmd = [bobine_bin, "--headless", "--private", "--no-resume", "--hwdec", hwdec]
    if ffmpeg_lib_dir:
        cmd += ["--ffmpeg-lib-dir", ffmpeg_lib_dir]
    cmd += extra + ["--", clip]
    return cmd

def stats_str(vals, unit="ms"):
    if not vals:
        return "n=0"
    s = sorted(vals)
    return f"n={len(s)} min={s[0]:.2f}{unit} med={statistics.median(s):.2f}{unit} worst={s[-1]:.2f}{unit}"

def stop_and_reap(p):
    if p is None:
        return
    if p.poll() is None:
        p.terminate()
        try:
            p.wait(timeout=5)
        except subprocess.TimeoutExpired:
            p.kill()
            p.wait()
    else:
        p.wait()

def cleanup_files(paths):
    for path in paths:
        if path and os.path.exists(path):
            try:
                os.unlink(path)
            except OSError:
                pass

def run_capture(cmd):
    stamp = time.monotonic_ns()
    out_path = os.path.join(workdir, f"cap-out-{stamp}.log")
    err_path = os.path.join(workdir, f"cap-err-{stamp}.log")
    p = None
    try:
        with open(out_path, "wb") as out_f, open(err_path, "wb") as err_f:
            t0 = time.monotonic_ns()
            p = subprocess.Popen(cmd, stdout=out_f, stderr=err_f)
            _, status, rusage = os.wait4(p.pid, 0)
            t1 = time.monotonic_ns()
        rc = os.waitstatus_to_exitcode(status)
        p = None
        with open(out_path, "r", encoding="utf-8", errors="replace") as f:
            out = f.read()
        with open(err_path, "r", encoding="utf-8", errors="replace") as f:
            err = f.read()
        peak_rss_mib = rusage.ru_maxrss / 1024.0
        return rc, (t1 - t0) / 1e6, peak_rss_mib, out, err
    finally:
        stop_and_reap(p)
        cleanup_files([out_path, err_path])

def measure_bobine_launch(clip, hwdec):
    rc, exit_ms, rss_mib, out, err = run_capture(
        bobine_cmd(clip, hwdec, ["--duration-ms", "1500", "--report"])
    )
    if rc != 0:
        raise RuntimeError(f"bobine launch failed rc={rc}: {err.strip()}")
    m_rendered = re.search(r"frames_rendered=(\d+)", out)
    if not m_rendered or int(m_rendered.group(1)) < 1:
        raise RuntimeError(f"bobine launch rendered < 1 frame:\n{out}")
    m_ff = re.search(r"first_frame_us=(\d+)", out)
    if not m_ff:
        raise RuntimeError(f"bobine launch missing numeric first_frame_us:\n{out}")
    m_dec = re.search(r"hwdec=([^\n]+)", out)
    return int(m_ff.group(1)) / 1000.0, exit_ms, rss_mib, (m_dec.group(1) if m_dec else "unknown")

def measure_mpv_launch(clip, hwdec_arg):
    stamp = time.monotonic_ns()
    sock_path = os.path.join(workdir, f"mpv-launch-{stamp}.sock")
    err_path = os.path.join(workdir, f"mpv-launch-err-{stamp}.log")
    cmd = [
        "mpv", "--no-config", "--vo=null", "--ao=null",
        f"--hwdec={hwdec_arg}", "--frames=1",
        "--term-playing-msg=FIRST_FRAME_READY",
        f"--input-ipc-server={sock_path}",
        clip,
    ]
    t0 = time.monotonic_ns()
    first_ms = None
    p = None
    try:
        with open(err_path, "wb") as err_f:
            p = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=err_f, text=True, errors="replace")
            for line in p.stdout:
                if "FIRST_FRAME_READY" in line and first_ms is None:
                    first_ms = (time.monotonic_ns() - t0) / 1e6
            _, status, rusage = os.wait4(p.pid, 0)
            p.stdout.close()
            p = None
        exit_ms = (time.monotonic_ns() - t0) / 1e6
        rc = os.waitstatus_to_exitcode(status)
        if rc != 0:
            with open(err_path, "r", encoding="utf-8", errors="replace") as f:
                err_text = f.read().strip()
            raise RuntimeError(f"mpv launch failed rc={rc}: {err_text}")
        if first_ms is None:
            raise RuntimeError("mpv launch did not emit FIRST_FRAME_READY")
        return first_ms, exit_ms, rusage.ru_maxrss / 1024.0
    finally:
        stop_and_reap(p)
        cleanup_files([sock_path, err_path])

def vlc_base_cmd(hw_arg):
    return [
        "vlc",
        "--ignore-config",
        "--no-media-library",
        "--no-metadata-network-access",
        "--no-video-title-show",
        "--vout=dummy",
        "--aout=dummy",
        f"--avcodec-hw={hw_arg}",
    ]

def vlc_check_error_line(line):
    if "Codec not supported" in line or "could not decode" in line or "unknown option" in line:
        raise RuntimeError(f"vlc decode/config error: {line.strip()}")

def vlc_read_until(pipe, buf, substr, timeout_s, hw_state):
    deadline = time.monotonic() + timeout_s
    while True:
        while b"\n" in buf:
            line_b, buf = buf.split(b"\n", 1)
            line = line_b.decode("utf-8", "replace")
            vlc_check_error_line(line)
            if "for hardware decoding" in line:
                hw_state["active"] = "vaapi"
            if substr in line:
                return line.strip(), buf
        remaining = deadline - time.monotonic()
        if remaining <= 0:
            raise RuntimeError(f"vlc timed out waiting for {substr!r}")
        ready, _, _ = select.select([pipe], [], [], min(0.1, remaining))
        if not ready:
            continue
        chunk = os.read(pipe.fileno(), 4096)
        if not chunk:
            raise RuntimeError(f"vlc stderr closed before {substr!r}")
        buf += chunk

def format_decoder_counts(counts):
    if not counts:
        return "unknown"
    return ", ".join(f"{k} x{counts[k]}" for k in sorted(counts))

def vlc_consume_buf(buf, hw_state, flush=False):
    while b"\n" in buf:
        line_b, buf = buf.split(b"\n", 1)
        line = line_b.decode("utf-8", "replace")
        vlc_check_error_line(line)
        if "for hardware decoding" in line:
            hw_state["active"] = "vaapi"
    if flush and buf:
        line = buf.decode("utf-8", "replace")
        vlc_check_error_line(line)
        if "for hardware decoding" in line:
            hw_state["active"] = "vaapi"
        buf = b""
    return buf

def measure_vlc_launch(clip, hw_arg):
    cmd = vlc_base_cmd(hw_arg) + [
        "--intf", "dummy", "--run-time=1", "--play-and-exit", "-vv", clip,
    ]
    p = None
    stderr_pipe = None
    first_ms = None
    hw_state = {"active": "software"}
    buf = b""
    t0 = time.monotonic_ns()
    try:
        p = subprocess.Popen(
            cmd, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE
        )
        stderr_pipe = p.stderr
        _, buf = vlc_read_until(stderr_pipe, buf, "Received first picture", 10.0, hw_state)
        first_ms = (time.monotonic_ns() - t0) / 1e6
        # Process already-buffered lines, drain stderr to EOF, and reap within the deadline.
        buf = vlc_consume_buf(buf, hw_state, flush=False)
        deadline = time.monotonic() + 10.0
        stderr_eof = False
        reaped = None
        while True:
            if not stderr_eof:
                remaining = deadline - time.monotonic()
                if remaining <= 0:
                    raise RuntimeError("vlc timed out draining stderr")
                ready, _, _ = select.select([stderr_pipe], [], [], min(0.1, remaining))
                if ready:
                    chunk = os.read(stderr_pipe.fileno(), 4096)
                    if not chunk:
                        stderr_eof = True
                        buf = vlc_consume_buf(buf, hw_state, flush=True)
                    else:
                        buf += chunk
                        buf = vlc_consume_buf(buf, hw_state, flush=False)
            if reaped is None:
                wpid, wstatus, wrusage = os.wait4(p.pid, os.WNOHANG)
                if wpid == p.pid:
                    reaped = (wstatus, wrusage)
                    p = None
            if stderr_eof and reaped is not None:
                break
            if stderr_eof and reaped is None:
                if time.monotonic() >= deadline:
                    raise RuntimeError("vlc timed out waiting for process exit")
                time.sleep(0.01)
        status, rusage = reaped
        exit_ms = (time.monotonic_ns() - t0) / 1e6
        rc = os.waitstatus_to_exitcode(status)
        if rc != 0:
            raise RuntimeError(f"vlc launch failed rc={rc}")
        return first_ms, exit_ms, rusage.ru_maxrss / 1024.0, hw_state["active"]
    finally:
        if stderr_pipe is not None:
            try:
                stderr_pipe.close()
            except OSError:
                pass
        stop_and_reap(p)

def measure_vlc_warm_seek(clip, hw_arg, target_sec=5):
    cmd = vlc_base_cmd(hw_arg) + [
        "--intf", "oldrc", "--rc-fake-tty", "-vv", clip,
    ]
    p = None
    hw_state = {"active": "software"}
    buf = b""
    try:
        p = subprocess.Popen(
            cmd, stdin=subprocess.PIPE, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE
        )
        _, buf = vlc_read_until(p.stderr, buf, "Received first picture", 10.0, hw_state)
        _, buf = vlc_read_until(p.stderr, buf, "Decoder wait done", 5.0, hw_state)
        # Warm one seek to 2 s.
        p.stdin.write(b"seek 2\n")
        p.stdin.flush()
        _, buf = vlc_read_until(p.stderr, buf, "Decoder wait done", 5.0, hw_state)
        t0 = time.monotonic_ns()
        p.stdin.write(f"seek {int(target_sec)}\n".encode("ascii"))
        p.stdin.flush()
        _, buf = vlc_read_until(p.stderr, buf, "Decoder wait done", 5.0, hw_state)
        seek_ms = (time.monotonic_ns() - t0) / 1e6
        try:
            p.stdin.write(b"quit\n")
            p.stdin.flush()
        except OSError:
            pass
        return seek_ms, hw_state["active"]
    finally:
        stop_and_reap(p)

def mpv_ipc_connect(sock_path, timeout_s=5.0):
    deadline = time.monotonic() + timeout_s
    while time.monotonic() < deadline:
        if os.path.exists(sock_path):
            try:
                s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
                s.connect(sock_path)
                s.settimeout(10.0)
                return s
            except OSError:
                s.close()
        time.sleep(0.01)
    raise RuntimeError("timed out waiting for mpv IPC socket")

def mpv_send(s, payload):
    s.sendall((json.dumps(payload) + "\n").encode("utf-8"))

def mpv_recv_lines(s, buf, deadline):
    while b"\n" not in buf:
        remaining = deadline - time.monotonic()
        if remaining <= 0:
            raise RuntimeError("timed out waiting for mpv IPC response")
        s.settimeout(remaining)
        try:
            chunk = s.recv(4096)
        except socket.timeout as exc:
            raise RuntimeError("timed out waiting for mpv IPC response") from exc
        if not chunk:
            raise RuntimeError("mpv IPC closed unexpectedly")
        buf += chunk
    line, rest = buf.split(b"\n", 1)
    return json.loads(line.decode("utf-8")), rest

def mpv_wait_event(s, buf, event_name, deadline):
    while True:
        msg, buf = mpv_recv_lines(s, buf, deadline)
        if msg.get("event") == event_name:
            return msg, buf

def mpv_wait_request(s, buf, request_id, deadline):
    while True:
        msg, buf = mpv_recv_lines(s, buf, deadline)
        if msg.get("request_id") == request_id:
            return msg, buf

def measure_mpv_warm_seek(clip, hwdec_arg, count, target_sec=5.45):
    stamp = time.monotonic_ns()
    sock_path = os.path.join(workdir, f"mpv-seek-{stamp}.sock")
    err_path = os.path.join(workdir, f"mpv-seek-err-{stamp}.log")
    cmd = [
        "mpv", "--no-config", "--vo=null", "--ao=null",
        f"--hwdec={hwdec_arg}", "--keep-open=yes",
        f"--input-ipc-server={sock_path}",
        clip,
    ]
    p = None
    s = None
    buf = b""
    hw_actual = "unavailable"
    try:
        with open(err_path, "wb") as err_f:
            p = subprocess.Popen(cmd, stdout=subprocess.DEVNULL, stderr=err_f)
        s = mpv_ipc_connect(sock_path)

        # Wait for active playback so hwdec-current reflects the real active decoder.
        _, buf = mpv_wait_event(s, buf, "playback-restart", time.monotonic() + 10.0)
        deadline = time.monotonic() + 5.0
        got_time_pos = False
        while time.monotonic() < deadline:
            mpv_send(s, {"command": ["get_property", "time-pos"], "request_id": 99})
            msg, buf = mpv_wait_request(s, buf, 99, deadline)
            if msg.get("error") == "success" and isinstance(msg.get("data"), (int, float)):
                got_time_pos = True
                break
            time.sleep(0.02)
        if not got_time_pos:
            raise RuntimeError("mpv did not report numeric time-pos before deadline")

        mpv_send(s, {"command": ["get_property", "hwdec-current"], "request_id": 100})
        msg, buf = mpv_wait_request(s, buf, 100, time.monotonic() + 5.0)
        if msg.get("error") == "success" and msg.get("data") is not None:
            hw_actual = str(msg.get("data"))
        else:
            hw_actual = "unavailable"

        mpv_send(s, {"command": ["set_property", "pause", True], "request_id": 101})
        _, buf = mpv_wait_request(s, buf, 101, time.monotonic() + 5.0)

        # Warm one seek to 2.0 s.
        mpv_send(s, {"command": ["seek", 2.0, "absolute+exact"], "request_id": 102})
        _, buf = mpv_wait_event(s, buf, "playback-restart", time.monotonic() + 10.0)

        samples = []
        for i in range(count):
            t0 = time.monotonic_ns()
            mpv_send(s, {"command": ["seek", target_sec, "absolute+exact"], "request_id": 200 + i})
            _, buf = mpv_wait_event(s, buf, "playback-restart", time.monotonic() + 10.0)
            samples.append((time.monotonic_ns() - t0) / 1e6)
        try:
            mpv_send(s, {"command": ["quit"]})
        except OSError:
            pass
    finally:
        if s is not None:
            try:
                s.close()
            except OSError:
                pass
        stop_and_reap(p)
        cleanup_files([sock_path, err_path])
    return samples, hw_actual

def measure_bobine_seek(clip, hwdec):
    rc, _, rss_mib, out, err = run_capture(
        bobine_cmd(
            clip,
            hwdec,
            ["--seek-at-ms", "250", "--seek-to-ms", "5450", "--duration-ms", "1500", "--report"],
        )
    )
    if rc != 0:
        raise RuntimeError(f"bobine seek failed rc={rc}: {err.strip()}")
    m_done = re.search(r"seeks_completed=(\d+)", out)
    if not m_done or int(m_done.group(1)) < 1:
        raise RuntimeError(f"bobine seek did not complete:\n{out}")
    m_sk = re.search(r"seek_complete_us=(\d+)", out)
    if not m_sk:
        raise RuntimeError(f"bobine seek missing numeric seek_complete_us:\n{out}")
    m_pts = re.search(r"seek_frame_pts_ns=(-?\d+)", out)
    if not m_pts:
        raise RuntimeError(f"bobine seek missing numeric seek_frame_pts_ns:\n{out}")
    seek_pts_ns = int(m_pts.group(1))
    if not (5_000_000_000 <= seek_pts_ns <= 6_000_000_000):
        raise RuntimeError(f"bobine seek landed outside 5.0..6.0s (got {seek_pts_ns}):\n{out}")
    m_dec = re.search(r"hwdec=([^\n]+)", out)
    return {
        "seek_ms": int(m_sk.group(1)) / 1000.0,
        "seeks_completed": int(m_done.group(1)),
        "seek_pts_ns": seek_pts_ns,
        "decoder": m_dec.group(1) if m_dec else "unknown",
        "rss_mib": rss_mib,
    }

def read_proc_cpu_ticks(pid):
    with open(f"/proc/{pid}/stat", "r", encoding="utf-8") as f:
        data = f.read()
    rparen = data.rfind(")")
    fields = data[rparen + 2:].split()
    return int(fields[11]) + int(fields[12])

def measure_paused_cpu(label, cmd, settle_s, measure_s):
    clk_tck = os.sysconf("SC_CLK_TCK")
    stamp = time.monotonic_ns()
    out_path = os.path.join(workdir, f"pause-out-{label}-{stamp}.log")
    err_path = os.path.join(workdir, f"pause-err-{label}-{stamp}.log")
    p = None
    try:
        with open(out_path, "wb") as out_f, open(err_path, "wb") as err_f:
            p = subprocess.Popen(cmd, stdout=out_f, stderr=err_f)
        time.sleep(settle_s)
        if p.poll() is not None:
            with open(err_path, "r", encoding="utf-8", errors="replace") as f:
                err_text = f.read().strip()
            raise RuntimeError(f"{label} exited before CPU sampling rc={p.returncode}: {err_text}")
        c0 = read_proc_cpu_ticks(p.pid)
        t0 = time.monotonic()
        time.sleep(measure_s)
        if p.poll() is not None:
            with open(err_path, "r", encoding="utf-8", errors="replace") as f:
                err_text = f.read().strip()
            raise RuntimeError(f"{label} exited during CPU sampling rc={p.returncode}: {err_text}")
        c1 = read_proc_cpu_ticks(p.pid)
        t1 = time.monotonic()
        wall_s = max(t1 - t0, 1e-6)
        cpu_s = (c1 - c0) / clk_tck
        pct = 100.0 * cpu_s / wall_s
        rss_mib = 0.0
        try:
            with open(f"/proc/{p.pid}/status", "r", encoding="utf-8") as f:
                for line in f:
                    if line.startswith("VmHWM:"):
                        rss_mib = int(line.split()[1]) / 1024.0
                        break
        except OSError:
            pass
        stop_and_reap(p)
        p = None
        with open(err_path, "r", encoding="utf-8", errors="replace") as f:
            err_text = f.read()
        if label == "vlc":
            for line in err_text.splitlines():
                vlc_check_error_line(line)
        with open(out_path, "r", encoding="utf-8", errors="replace") as f:
            out = f.read()
        return pct, wall_s, cpu_s, rss_mib, out
    finally:
        stop_and_reap(p)
        cleanup_files([out_path, err_path])

def parse_sustained(out, err, wall_ms, rss_mib):
    def grab(pat, default="n/a"):
        m = re.search(pat, out)
        return m.group(1) if m else default
    return {
        "wall_ms": round(wall_ms, 1),
        "decoder": grab(r"hwdec=([^\n]+)"),
        "decoded": grab(r"frames_decoded=(\d+)"),
        "rendered": grab(r"frames_rendered=(\d+)"),
        "dropped": grab(r"frames_dropped=(\d+)"),
        "underruns": grab(r"underruns=(\d+)"),
        "sync_status": grab(r"sync: ([^,]+)"),
        "sync_med_ns": grab(r"median=(\d+)"),
        "sync_p95_ns": grab(r"p95=(\d+)"),
        "sync_max_ns": grab(r"max=(\d+)"),
        "cpu_pct": grab(r"cpu: ([0-9.]+)%"),
        "peak_rss_mib": round(rss_mib, 2),
        "stderr": err.strip().splitlines()[:2],
    }

# Warm up once per player/path so OS userspace pages are resident.
measure_bobine_launch(clip_1080, "off")
measure_bobine_launch(clip_1080, "auto")
if have_mpv:
    measure_mpv_launch(clip_1080, "no")
    measure_mpv_launch(clip_1080, "vaapi")
if have_vlc:
    measure_vlc_launch(clip_1080, "none")
    measure_vlc_launch(clip_1080, "vaapi")

for label, b_hw, m_hw, v_hw in [("software", "off", "no", "none"), ("vaapi", "auto", "vaapi", "vaapi")]:
    print(f"\n--- Launch to first frame ({label}, 1080p60 indexed MKV, {pairs} alternating pairs) ---")
    b_first = []
    b_exit = []
    b_decs = {}
    m_first = []
    m_exit = []
    v_first = []
    v_exit = []
    v_decs = {}
    for i in range(pairs):
        order = ["bobine", "mpv", "vlc"]
        rot = i % 3
        order = order[rot:] + order[:rot]
        for player in order:
            if player == "bobine":
                bf, be, _, b_dec = measure_bobine_launch(clip_1080, b_hw)
                b_first.append(bf)
                b_exit.append(be)
                b_decs[b_dec] = b_decs.get(b_dec, 0) + 1
            elif player == "mpv" and have_mpv:
                mf, me, _ = measure_mpv_launch(clip_1080, m_hw)
                m_first.append(mf)
                m_exit.append(me)
            elif player == "vlc" and have_vlc:
                vf, ve, _, v_dec = measure_vlc_launch(clip_1080, v_hw)
                v_first.append(vf)
                v_exit.append(ve)
                v_decs[v_dec] = v_decs.get(v_dec, 0) + 1
    b_dec_summary = format_decoder_counts(b_decs)
    v_dec_summary = format_decoder_counts(v_decs)
    print(f"bobine_headless ({b_dec_summary}) first_frame_us: {stats_str(b_first)}")
    print(f"bobine_headless ({b_dec_summary}) process_exit (duration_ms=1500): {stats_str(b_exit)}")
    if have_mpv:
        print(f"mpv_null ({m_hw}) first_frame: {stats_str(m_first)}")
        print(f"mpv_null ({m_hw}) process_exit: {stats_str(m_exit)}")
    if have_vlc:
        print(f"vlc_dummy ({v_hw} -> {v_dec_summary}) first_frame: {stats_str(v_first)}")
        print(f"vlc_dummy ({v_hw} -> {v_dec_summary}) process_exit (run-time=1): {stats_str(v_exit)}")
    else:
        print("vlc: not installed (skipped)")

    print(f"\n--- Warm seek ({label}, 1080p60 indexed MKV, {pairs} alternating pairs at 5.45 s; VLC oldrc integer 5 s) ---")
    b_seeks = []
    b_seek_ok = 0
    b_seek_pts = set()
    b_seek_decs = {}
    m_seeks = []
    m_seek_decs = {}
    v_seeks = []
    v_seek_decs = {}
    for i in range(pairs):
        order = ["bobine", "mpv", "vlc"]
        rot = i % 3
        order = order[rot:] + order[:rot]
        for player in order:
            if player == "bobine":
                sres = measure_bobine_seek(clip_1080, b_hw)
                b_seeks.append(sres["seek_ms"])
                b_seek_ok += sres["seeks_completed"]
                b_seek_pts.add(sres["seek_pts_ns"])
                dec = sres["decoder"]
                b_seek_decs[dec] = b_seek_decs.get(dec, 0) + 1
            elif player == "mpv" and have_mpv:
                ms, m_hw_actual = measure_mpv_warm_seek(clip_1080, m_hw, 1, 5.45)
                m_seeks.extend(ms)
                m_seek_decs[m_hw_actual] = m_seek_decs.get(m_hw_actual, 0) + 1
            elif player == "vlc" and have_vlc:
                vs, v_seek_dec = measure_vlc_warm_seek(clip_1080, v_hw, 5)
                v_seeks.append(vs)
                v_seek_decs[v_seek_dec] = v_seek_decs.get(v_seek_dec, 0) + 1
    print(f"bobine_headless ({format_decoder_counts(b_seek_decs)}) seek_complete_us: {stats_str(b_seeks)} seeks_completed={b_seek_ok}/{pairs} seek_frame_pts_range=({min(b_seek_pts)}..{max(b_seek_pts)})")
    if have_mpv:
        print(f"mpv_null_ipc (hwdec-current={format_decoder_counts(m_seek_decs)}) warm_seek (5.45s): {stats_str(m_seeks)}")
    if have_vlc:
        print(f"vlc_oldrc ({v_hw} -> {format_decoder_counts(v_seek_decs)}) warm_seek (5s): {stats_str(v_seeks)}")

print(f"\n--- Paused CPU ({paused_secs}s steady window; Bobine keeps transport controls visible while paused) ---")
b_pause_cmd = bobine_cmd(
    clip_1080,
    "off",
    ["--pause-at-ms", "200", "--pause-ms", str((paused_secs + 10) * 1000), "--duration-ms", str((paused_secs + 8) * 1000), "--report"],
)
b_pct, b_ws, b_cs, b_rss, _ = measure_paused_cpu("bobine", b_pause_cmd, 1.5, paused_secs)
print(f"bobine_headless (software): cpu={b_pct:.3f}% (cpu_s={b_cs:.3f} wall_s={b_ws:.2f}) peak_rss={b_rss:.2f}MiB")

if have_mpv:
    mpv_pause_sock = os.path.join(workdir, "mpv-pause.sock")
    mpv_pause_cmd = [
        "mpv", "--no-config", "--vo=null", "--ao=null", "--hwdec=no",
        "--pause", "--keep-open=yes", f"--input-ipc-server={mpv_pause_sock}", clip_1080,
    ]
    m_pct, m_ws, m_cs, m_rss, _ = measure_paused_cpu("mpv", mpv_pause_cmd, 1.5, paused_secs)
    if os.path.exists(mpv_pause_sock):
        os.unlink(mpv_pause_sock)
    print(f"mpv_null (software): cpu={m_pct:.3f}% (cpu_s={m_cs:.3f} wall_s={m_ws:.2f}) peak_rss={m_rss:.2f}MiB")

if have_vlc:
    vlc_pause_cmd = vlc_base_cmd("none") + ["--intf", "dummy", "--start-paused", clip_1080]
    v_pct, v_ws, v_cs, v_rss, _ = measure_paused_cpu("vlc", vlc_pause_cmd, 1.5, paused_secs)
    print(f"vlc_dummy (software): cpu={v_pct:.3f}% (cpu_s={v_cs:.3f} wall_s={v_ws:.2f}) peak_rss={v_rss:.2f}MiB")
else:
    print("vlc: not installed (skipped)")

print(f"\n--- Sustained playback (1080p60 for {sustained_1080}s, 4K60 for {sustained_4k}s) ---")
for clip_label, clip_path, dur_s in [("1080p60", clip_1080, sustained_1080), ("4k60", clip_4k, sustained_4k)]:
    for hw in ["off", "auto"]:
        rc, wall_ms, rss_mib, out, err = run_capture(
            bobine_cmd(clip_path, hw, ["--duration-ms", str(dur_s * 1000), "--report"])
        )
        if rc != 0:
            print(f"bobine {clip_label} hwdec={hw}: FAILED rc={rc} err={err.strip()}")
        else:
            info = parse_sustained(out, err, wall_ms, rss_mib)
            print(f"bobine {clip_label} hwdec={hw}: {json.dumps(info)}")
PY

section "100 open/close/demux/decode/release cycles (after 10 warm-up cycles)"
blood test pipeline/player/player_stability_tests.blood --release --show-output 2>&1

if [[ $SKIP_PROFILE -eq 0 ]]; then
    section "Allocation profile (blood profile bobine.main --alloc --heap-live)"
    prof_args=(--headless --private --play-to-end --no-resume)
    if [[ -n "$FFMPEG_LIB_DIR" ]]; then
        prof_args+=(--ffmpeg-lib-dir "$FFMPEG_LIB_DIR")
    fi
    prof_args+=(fixtures/reference-h264-aac.mkv)
    blood profile bobine.main --alloc --heap-live --no-checksum -- "${prof_args[@]}" 2>&1
fi
