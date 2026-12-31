#!/usr/bin/env bash
# Runs the full compatibility matrix verification against a fresh release binary.
set -euo pipefail

export LC_ALL=C
export LANG=C

ffmpeg_lib_dir="${BOBINE_FFMPEG_LIB_DIR:-/tmp/bobine-ffmpeg-lgpl-prefix/lib}"
while [ "$#" -gt 0 ]; do
	case "$1" in
	--ffmpeg-lib-dir)
		ffmpeg_lib_dir="${2:?missing value for --ffmpeg-lib-dir}"
		shift 2
		;;
	--help|-h)
		echo "usage: $0 [--ffmpeg-lib-dir DIR]"
		exit 0
		;;
	*)
		echo "verify-compat-matrix: unknown option: $1" >&2
		exit 2
		;;
	esac
done

for tool in blood ffmpeg sha256sum python3; do
	if ! command -v "$tool" >/dev/null 2>&1; then
		echo "verify-compat-matrix: missing required tool: $tool" >&2
		exit 1
	fi
done

if [ ! -d "$ffmpeg_lib_dir" ]; then
	echo "verify-compat-matrix: FFmpeg lib dir not found: $ffmpeg_lib_dir" >&2
	exit 1
fi

repo_root="$(cd "$(dirname "$0")/.." && pwd)"
workdir="$(mktemp -d "${TMPDIR:-/tmp}/bobine-compat.XXXXXX")"
trap 'rm -rf "$workdir"' EXIT

bin="$workdir/bobine"
echo "=== Building release binary into $bin ==="
(
	cd "$repo_root"
	blood build --opt 3 --lto thin -o "$bin"
)

echo "=== Host environment ==="
uname -srm
if command -v lscpu >/dev/null 2>&1; then
	lscpu | awk -F: '/Model name/ { sub(/^[ \t]+/, "", $2); print "cpu:", $2; exit }'
fi
echo "ffmpeg_lib_dir: $ffmpeg_lib_dir"

pass_count=0
fail_count=0
record_row() {
	local name="$1"
	local status="$2"
	local detail="$3"
	printf 'MATRIX_ROW\t%s\t%s\t%s\n' "$status" "$name" "$detail"
	if [ "$status" = "PASS" ]; then
		pass_count=$((pass_count + 1))
	else
		fail_count=$((fail_count + 1))
	fi
}

# Expected SHA-256 checksums for the 20 matrix media fixtures.
declare -a FIXTURES=(
	"fixtures/reference-h264-aac.mkv|0da9dc0018e78cd76508fdf20b81c7310643e5a2e958e025d92fa0809e71af88|av"
	"fixtures/reference-h264-aac-ass.mkv|f49e6944787779f7858d16984939fee19ccc199806e5698d1be40431ef5f5a4d|av"
	"fixtures/reference-h264-aac.mp4|f2ac767844242b25e2058da1ba912b295c7809b56e9a34c6c0a5228245af30ac|av"
	"fixtures/multi-audio-mixed-sr.mp4|eeec923f06a1c255b0acd07f5e70e45f7e96b2c139306764f9a8b4687561e227|av"
	"fixtures/reference-hevc-aac.mkv|a1736f3fd8b57883f5916a712f745152ab8aeb007273f96b3c4f7d23f896e727|av"
	"fixtures/reference-vp9-opus.webm|309d57f16340c65c5582216f3817458ad9be097e54c937ed29d370d2155ec7c1|av"
	"fixtures/reference-av1-opus.webm|b2840420fc939c68a005acfb3c688c9615d1492dd206ff49c5702f37d3ed6d73|av"
	"fixtures/reference-mjpeg-pcm.avi|2e6fc36eac4eb0f24c3c5edb23beb11d16e44580abd09e6fb800f62271f58906|av"
	"fixtures/reference-ffv1-pcm.mkv|68e088655b0609d131c4323e1de1eadfaec0cfff4c144cfe5444baa7d544b216|av"
	"fixtures/rotated-90-vfr.mp4|3437de0d471bb120270512e618e03405631837b8e937adfb2555c7409f5d6658|v"
	"fixtures/silent-h264.mp4|171f1e5d1bde0eb0e4d704e67774abf9f53fe26c5461b988bee5e1c112bb1dae|v"
	"fixtures/reference-pcm16-stereo.wav|0b860f99fc0a9103d0298da78cb15bf04a0f28d86681a4934809fcc8eb7fb33a|a"
	"fixtures/reference-pcm24-mono.wav|161193544a706d8d5f73f66c632cfa2b5ddd0eb58ceaf0bfed7302be73d21e66|a"
	"fixtures/reference-16bit-mono.flac|d9b466fefe4a63a270774eddde81e77c7d4b1590b344bf4019d60755a8fb0069|a"
	"fixtures/reference-16bit-stereo.flac|cf844cb066abc5cf157fa2ceed5d45ff01f40ce6a771446ef87ab0dbe3643cac|a"
	"fixtures/reference-24bit-mono.flac|e463bd1826c0e9b245a0505b9215101a1f766cd0d5ac380f7f8cc33a87f04107|a"
	"fixtures/reference-24bit-stereo.flac|b3d5d52951e223b7195211b9014cd2a775131dea86546fe5f2784c2c7460d7bc|a"
	"fixtures/reference-stereo.mp3|d2e11eef73b40bcd99256168d14d390aaf6e5743cf80413f1be20e4e10afeb2f|a"
	"fixtures/reference-stereo.ogg|05f42120229b01c13c99cc4807099cf30736c73618cc1a9fbcf39d65d11d751c|a"
	"fixtures/reference-stereo.opus|15b65e04410afacce8b268b669a8f362535b42bf78541796c6adde6ac7ef036c|a"
)

echo "=== Verifying media fixtures ==="
for entry in "${FIXTURES[@]}"; do
	IFS='|' read -r rel expected_sha kind <<<"$entry"
	full="$repo_root/$rel"
	if [ ! -f "$full" ]; then
		record_row "$rel" "FAIL" "missing fixture file"
		continue
	fi
	actual_sha="$(sha256sum "$full" | awk '{ print $1 }')"
	if [ "$actual_sha" != "$expected_sha" ]; then
		record_row "$rel" "FAIL" "sha256 mismatch got=$actual_sha"
		continue
	fi
	dec_out="$("$bin" --decode-check "$full" --ffmpeg-lib-dir "$ffmpeg_lib_dir" 2>&1)" || {
		record_row "$rel" "FAIL" "decode-check failed: $dec_out"
		continue
	}
	rep_out="$("$bin" "$full" --ffmpeg-lib-dir "$ffmpeg_lib_dir" --headless --private --play-to-end --report 2>&1)" || {
		record_row "$rel" "FAIL" "headless play-to-end failed: $rep_out"
		continue
	}
	vframes="$(printf '%s\n' "$rep_out" | sed -n 's/.*frames_rendered=\([0-9]*\).*/\1/p' | head -n1)"
	aframes="$(printf '%s\n' "$rep_out" | sed -n 's/.*frames_played=\([0-9]*\).*/\1/p' | head -n1)"
	ended="$(printf '%s\n' "$rep_out" | sed -n 's/.*reached_ended=\([a-z]*\).*/\1/p' | head -n1)"
	ok=1
	if [ "$ended" != "true" ]; then ok=0; fi
	if [[ "$kind" == *v* ]] && [ "${vframes:-0}" -eq 0 ]; then ok=0; fi
	if [[ "$kind" == *a* ]] && [ "${aframes:-0}" -eq 0 ]; then ok=0; fi
	if [ "$ok" -eq 1 ]; then
		record_row "$rel" "PASS" "sha256=ok frames_rendered=${vframes:-0} frames_played=${aframes:-0} reached_ended=$ended"
	else
		record_row "$rel" "FAIL" "frames_rendered=${vframes:-0} frames_played=${aframes:-0} reached_ended=${ended:-missing}"
	fi
done

echo "=== Generating and verifying two-hour (7,200 s) FLAC recording ==="
two_hour_flac="$workdir/two-hour-48k-stereo.flac"
ffmpeg -hide_banner -loglevel error -y \
	-f lavfi -i "anullsrc=r=48000:cl=stereo:d=7200" \
	-c:a flac -sample_fmt s16 -compression_level 5 \
	"$two_hour_flac"
flac_bytes="$(stat -c '%s' "$two_hour_flac")"
flac_sha="$(sha256sum "$two_hour_flac" | awk '{ print $1 }')"

flac_metrics="$(python3 - "$bin" "$two_hour_flac" "$workdir/two-hour.cfg" "$workdir" <<'PY'
import os, re, subprocess, sys, threading
bin_path, flac_path, cfg_dir, workdir = sys.argv[1:5]
os.makedirs(cfg_dir, exist_ok=True)

def run_measured(tag, cmd, timeout_s=15):
    out_path = os.path.join(workdir, f"two-hour-{tag}.stdout")
    err_path = os.path.join(workdir, f"two-hour-{tag}.stderr")
    timed_out = [False]
    with open(out_path, "wb") as fout, open(err_path, "wb") as ferr:
        proc = subprocess.Popen(cmd, stdout=fout, stderr=ferr)
        def kill_on_timeout():
            timed_out[0] = True
            try:
                proc.kill()
            except OSError:
                pass
        timer = threading.Timer(timeout_s, kill_on_timeout)
        timer.start()
        try:
            _, status, rusage = os.wait4(proc.pid, 0)
        finally:
            timer.cancel()
    with open(out_path, "r", encoding="utf-8", errors="replace") as f:
        out = f.read()
    with open(err_path, "r", encoding="utf-8", errors="replace") as f:
        err = f.read()
    rc = -1 if timed_out[0] else os.waitstatus_to_exitcode(status)
    return rc, rusage.ru_maxrss / 1024.0, out, err, timed_out[0]

def check_report(tag, out, peak_mib, expect_ended=None, expect_paused=False, min_frames=1):
    line_tm = next((l for l in out.splitlines() if l.startswith("timing:")), "")
    line_pb = next((l for l in out.splitlines() if l.startswith("playback:")), "")
    line_au = next((l for l in out.splitlines() if l.startswith("audio:")), "")
    m_seek = re.search(r"\bseeks_completed=(\d+)\b", line_pb)
    m_end = re.search(r"\breached_ended=(true|false)\b", line_pb)
    m_active = re.search(r"\bactive_ms=(\d+)\b", line_tm)
    m_paused = re.search(r"\bpaused_ms=(\d+)\b", line_tm)
    m_frames = re.search(r"\bframes_played=(\d+)\b", line_au)
    m_under = re.search(r"\bunderruns=(\d+)\b", line_au)
    m_intr = re.search(r"\baudio_interrupted=(true|false)\b", line_au)
    m_aeof = re.search(r"\baudio_eof=(true|false)\b", line_au)
    seeks = int(m_seek.group(1)) if m_seek else -1
    ended = m_end.group(1) if m_end else "missing"
    active_ms = int(m_active.group(1)) if m_active else -1
    paused_ms = int(m_paused.group(1)) if m_paused else -1
    frames = int(m_frames.group(1)) if m_frames else -1
    underruns = int(m_under.group(1)) if m_under else -1
    interrupted = m_intr.group(1) if m_intr else "missing"
    aeof = m_aeof.group(1) if m_aeof else "missing"
    errs = []
    if seeks != 1:
        errs.append(f"{tag}:seeks_completed={seeks}")
    if frames < min_frames:
        errs.append(f"{tag}:frames_played={frames}<{min_frames}")
    if underruns != 0:
        errs.append(f"{tag}:underruns={underruns}")
    if interrupted != "false":
        errs.append(f"{tag}:audio_interrupted={interrupted}")
    if expect_paused and (paused_ms < 100 or active_ms < 500):
        errs.append(f"{tag}:paused_ms={paused_ms},active_ms={active_ms}")
    if expect_ended is not None and ended != expect_ended:
        errs.append(f"{tag}:reached_ended={ended}!={expect_ended}")
    if expect_ended == "true" and aeof != "true":
        errs.append(f"{tag}:audio_eof={aeof}")
    if peak_mib > 256.0:
        errs.append(f"{tag}:peak_rss_mib={peak_mib:.2f}>256.0")
    return errs, frames, line_pb, line_au

# 1. Full whole-file decode check (7,200 s * 48,000 Hz = 345,600,000 frames).
rc, dec_rss, dec_out, dec_err, to = run_measured("decode", [bin_path, "--decode-check", flac_path], timeout_s=120)
if rc != 0 or to:
    print(f"FAIL decode-check rc={rc} timed_out={to} peak_rss_mib={dec_rss:.2f} err={dec_err.strip()[:200]}")
    sys.exit(1)
m_af = re.search(r"\baudio_frames=(\d+)\b", dec_out)
m_sr = re.search(r"\bsample_rate=(\d+)\b", dec_out)
dec_frames = int(m_af.group(1)) if m_af else -1
dec_sr = int(m_sr.group(1)) if m_sr else -1
if dec_frames != 345_600_000 or dec_sr != 48_000 or dec_rss > 256.0:
    print(f"FAIL decode-check audio_frames={dec_frames} sample_rate={dec_sr} peak_rss_mib={dec_rss:.2f}")
    sys.exit(1)

# 2. Forward seek to 01:59:59.2, pause for 200 ms, then resume and play through EOF.
# Reaching EOF within the 15 s timeout proves playback resumed after pausing.
rc, fwd_rss, fwd_out, fwd_err, to = run_measured("fwd", [
    bin_path, flac_path, "--headless", "--private", "--config-dir", cfg_dir,
    "--seek-at-ms", "150", "--seek-to-ms", "7199200",
    "--pause-at-ms", "450", "--pause-ms", "200", "--play-to-end", "--report",
], timeout_s=15)
if rc != 0 or to:
    print(f"FAIL fwd rc={rc} timed_out={to} peak_rss_mib={fwd_rss:.2f} err={fwd_err.strip()[:200]}")
    sys.exit(1)
errs_fwd, fwd_frames, fwd_pb, fwd_au = check_report(
    "fwd", fwd_out, fwd_rss, expect_ended="true", expect_paused=True, min_frames=35_000,
)

# 3. Backward seek (play forward to 350 ms, seek back to 0 ms).
rc, bwd_rss, bwd_out, bwd_err, to = run_measured("bwd", [
    bin_path, flac_path, "--headless", "--private", "--config-dir", cfg_dir,
    "--seek-at-ms", "350", "--seek-to-ms", "0", "--duration-ms", "750", "--report",
], timeout_s=15)
if rc != 0 or to:
    print(f"FAIL bwd rc={rc} timed_out={to} peak_rss_mib={bwd_rss:.2f} err={bwd_err.strip()[:200]}")
    sys.exit(1)
errs_bwd, _, _, _ = check_report("bwd", bwd_out, bwd_rss, expect_ended="false")

# 4. Near-EOF seek (01:59:59.6) landing cleanly at EOF.
rc, eof_rss, eof_out, eof_err, to = run_measured("eof", [
    bin_path, flac_path, "--headless", "--private", "--config-dir", cfg_dir,
    "--seek-at-ms", "100", "--seek-to-ms", "7199600", "--play-to-end", "--report",
], timeout_s=15)
if rc != 0 or to:
    print(f"FAIL eof rc={rc} timed_out={to} peak_rss_mib={eof_rss:.2f} err={eof_err.strip()[:200]}")
    sys.exit(1)
errs_eof, _, _, _ = check_report("eof", eof_out, eof_rss, expect_ended="true")

all_errs = errs_fwd + errs_bwd + errs_eof
if all_errs:
    print(f"FAIL {' '.join(all_errs)}")
    sys.exit(1)
max_rss = max(dec_rss, fwd_rss, bwd_rss, eof_rss)
print(f"OK decode_frames={dec_frames} max_rss_mib={max_rss:.2f} dec_rss_mib={dec_rss:.2f} fwd_rss_mib={fwd_rss:.2f} bwd_rss_mib={bwd_rss:.2f} eof_rss_mib={eof_rss:.2f} {fwd_pb} {fwd_au}")
PY
)" && flac_ok=1 || flac_ok=0

if [ "$flac_ok" -eq 1 ]; then
	record_row "two-hour-flac" "PASS" "bytes=$flac_bytes sha256=$flac_sha $flac_metrics"
else
	record_row "two-hour-flac" "FAIL" "bytes=$flac_bytes $flac_metrics"
fi

echo "=== Verifying truncated inputs exit nonzero cleanly ==="
for rel in \
	"fixtures/reference-h264-aac.mkv" \
	"fixtures/reference-h264-aac.mp4" \
	"fixtures/reference-16bit-stereo.flac"; do
	base="$(basename "$rel")"
	trunc="$workdir/trunc-$base"
	head -c 512 "$repo_root/$rel" >"$trunc"
	set +e
	"$bin" --decode-check "$trunc" --ffmpeg-lib-dir "$ffmpeg_lib_dir" >/dev/null 2>&1
	rc=$?
	set -e
	if [ "$rc" -eq 1 ]; then
		record_row "truncated:$base" "PASS" "clean nonzero exit=$rc"
	else
		record_row "truncated:$base" "FAIL" "unexpected exit=$rc (expected 1)"
	fi
done

echo "=== Verifying impossible dimensions (synthetic header) ==="
bad_avi="$workdir/biheight-min.avi"
python3 - "$bad_avi" <<'PY'
import struct, sys
avih = struct.pack('<14I', 41667, 0, 0, 0x10, 1, 0, 1, 0, 320, 180, 0, 0, 0, 0)
strh = b'vidsMJPG' + struct.pack('<IHHIIIIII', 0, 0, 0, 0, 1, 24, 0, 1, 0) + struct.pack('<II', 0xFFFFFFFF, 0) + struct.pack('<4H', 0, 0, 0, 0)
strf = struct.pack('<IIIHH', 40, 320, 0x80000000, 1, 24) + b'MJPG' + struct.pack('<5I', 0, 0, 0, 0, 0)
strl = b'strl' + b'strh' + struct.pack('<I', len(strh)) + strh + b'strf' + struct.pack('<I', len(strf)) + strf
hdrl = b'hdrl' + b'avih' + struct.pack('<I', len(avih)) + avih + b'LIST' + struct.pack('<I', len(strl)) + strl
movi = b'movi00dc' + struct.pack('<II', 4, 0)
body = b'AVI LIST' + struct.pack('<I', len(hdrl)) + hdrl + b'LIST' + struct.pack('<I', len(movi)) + movi
with open(sys.argv[1], 'wb') as f:
    f.write(b'RIFF' + struct.pack('<I', len(body)) + body)
PY
set +e
"$bin" --decode-check "$bad_avi" --ffmpeg-lib-dir "$ffmpeg_lib_dir" >/dev/null 2>&1
rc=$?
set -e
if [ "$rc" -eq 1 ]; then
	record_row "impossible-dimensions:avi-biheight-min" "PASS" "clean nonzero exit=$rc"
else
	record_row "impossible-dimensions:avi-biheight-min" "FAIL" "unexpected exit=$rc (expected 1)"
fi

echo "=== Verifying non-UTF-8 filename (normal resume + --private DB integrity) ==="
nonutf8_status="$(python3 - "$bin" "$repo_root/fixtures/reference-h264-aac.mkv" "$workdir" "$ffmpeg_lib_dir" <<'PY'
import hashlib, os, re, shutil, sqlite3, subprocess, sys
bin_path, src, workdir, ff_dir = sys.argv[1:5]
cfg = os.path.join(workdir, "nonutf8-cfg")
os.makedirs(cfg, exist_ok=True)
dst = os.fsencode(os.path.join(workdir, "ep-")) + b"\xff\xfe.mkv"
shutil.copyfile(os.fsencode(src), dst)

def sha256(p):
    with open(p, "rb") as f:
        return hashlib.sha256(f.read()).hexdigest()

# 1. Normal run seeks past 00:00 and exits cleanly so bobine.sqlite holds a real resume row.
r1_out = os.path.join(workdir, "nonutf8-r1.stdout")
r1_err = os.path.join(workdir, "nonutf8-r1.stderr")
with open(r1_out, "wb") as fout, open(r1_err, "wb") as ferr:
    r1 = subprocess.run(
        [os.fsencode(bin_path), dst, b"--ffmpeg-lib-dir", os.fsencode(ff_dir),
         b"--config-dir", os.fsencode(cfg), b"--headless",
         b"--seek-at-ms", b"100", b"--seek-to-ms", b"5000",
         b"--duration-ms", b"600", b"--report"],
        stdout=fout, stderr=ferr,
    )
if r1.returncode != 0:
    with open(r1_err, "rb") as f:
        e = f.read().decode("utf-8", "replace")[:200]
    print(f"FAIL normal run rc={r1.returncode} err={e}")
    sys.exit(1)

db = os.path.join(cfg, "bobine.sqlite")
if not os.path.exists(db) or os.path.getsize(db) == 0:
    print("FAIL missing or empty profile sqlite after normal run")
    sys.exit(1)
canon = os.path.realpath(dst)
st = os.stat(canon)
conn = sqlite3.connect(db)
rows = conn.execute(
    "SELECT file_key, dev, ino, size, mtime_ns, position_ns, duration_ns FROM resume_points"
).fetchall()
conn.close()
if len(rows) != 1:
    print(f"FAIL expected exactly 1 seeded resume row, got={len(rows)}")
    sys.exit(1)
fk, dev, ino, size, mtime_ns, pos_ns, dur_ns = rows[0]
if bytes(fk) != canon:
    print("FAIL seeded resume row file_key does not match canonical non-UTF-8 path")
    sys.exit(1)
if (dev, ino, size, mtime_ns) != (st.st_dev, st.st_ino, st.st_size, st.st_mtime_ns):
    print(f"FAIL seeded resume row identity mismatch got={(dev, ino, size, mtime_ns)} want={(st.st_dev, st.st_ino, st.st_size, st.st_mtime_ns)}")
    sys.exit(1)
if pos_ns <= 0 or dur_ns <= 0:
    print(f"FAIL expected positive seeded resume position/duration, got={(pos_ns, dur_ns)}")
    sys.exit(1)
before = sha256(db)

# 2. Private run against same non-UTF-8 path must leave DB byte-identical and skip resume.
r2_out = os.path.join(workdir, "nonutf8-r2.stdout")
r2_err = os.path.join(workdir, "nonutf8-r2.stderr")
with open(r2_out, "wb") as fout, open(r2_err, "wb") as ferr:
    r2 = subprocess.run(
        [os.fsencode(bin_path), dst, b"--ffmpeg-lib-dir", os.fsencode(ff_dir),
         b"--config-dir", os.fsencode(cfg), b"--private", b"--headless",
         b"--duration-ms", b"300", b"--report"],
        stdout=fout, stderr=ferr,
    )
after = sha256(db)
with open(r2_out, "rb") as f:
    out2_raw = f.read()
with open(r2_err, "rb") as f:
    err2_raw = f.read()
if r2.returncode != 0:
    print(f"FAIL private run rc={r2.returncode}")
    sys.exit(1)
if before != after:
    print(f"FAIL private run modified sqlite before={before} after={after}")
    sys.exit(1)
for label, raw in (("stdout", out2_raw), ("stderr", err2_raw)):
    if b"ep-" in raw or b"\xff" in raw or b"\xfe" in raw:
        print(f"FAIL private {label} leaked non-UTF-8 filename")
        sys.exit(1)
    if b"resume_prompt" in raw:
        print(f"FAIL private {label} showed resume_prompt")
        sys.exit(1)
out2 = out2_raw.decode("utf-8", "replace")
if "player report: private (" not in out2:
    print("FAIL private report did not redact path")
    sys.exit(1)
m_vr = re.search(r"\bframes_rendered=(\d+)\b", out2)
m_af = re.search(r"\bframes_played=(\d+)\b", out2)
m_pts = re.search(r"\blast_shown_pts_ns=(\d+)\b", out2)
vr = int(m_vr.group(1)) if m_vr else 0
af = int(m_af.group(1)) if m_af else 0
pts = int(m_pts.group(1)) if m_pts else -1
if vr <= 0 or af <= 0:
    print(f"FAIL private playback stalled frames_rendered={vr} frames_played={af}")
    sys.exit(1)
if pts < 0 or pts >= 2_000_000_000:
    print(f"FAIL private playback did not start near 00:00 last_shown_pts_ns={pts}")
    sys.exit(1)
print(f"OK resume_rows={len(rows)} seeded_pos_ns={pos_ns} frames_rendered={vr} frames_played={af} last_shown_pts_ns={pts} sqlite_sha256={after}")
PY
)" && nonutf8_ok=1 || nonutf8_ok=0
if [ "$nonutf8_ok" -eq 1 ]; then
	record_row "non-utf8-filename:cli" "PASS" "$nonutf8_status"
else
	record_row "non-utf8-filename:cli" "FAIL" "$nonutf8_status"
fi

echo "=== Running Blood compatibility, First Evening, fault/privacy, lossless, format, and subtitle suites ==="
for suite in \
	pipeline/player/player_compat_matrix_tests.blood \
	pipeline/player/player_compat_recovery_tests.blood \
	pipeline/player/player_first_evening_tests.blood \
	pipeline/player/player_fault_privacy_tests.blood \
	pipeline/player/player_lossless_tests.blood \
	pipeline/player/player_formats_tests.blood \
	pipeline/player/player_subtitles_tests.blood; do
	suite_out="$(cd "$repo_root" && BOBINE_FFMPEG_LIB_DIR="$ffmpeg_lib_dir" BLOOD_JOBS=2 blood test "$suite" 2>&1)" && suite_ok=1 || suite_ok=0
	summary="$(printf '%s\n' "$suite_out" | grep -E 'executed=|passed=|tests? ' | tail -n1 || true)"
	if [ "$suite_ok" -eq 1 ]; then
		record_row "blood:$suite" "PASS" "${summary:-ok}"
	else
		printf '%s\n' "$suite_out" >&2
		record_row "blood:$suite" "FAIL" "${summary:-failed}"
	fi
done

echo "=== Summary: pass=$pass_count fail=$fail_count ==="
if [ "$fail_count" -ne 0 ]; then
	exit 1
fi
