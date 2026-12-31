#!/usr/bin/env bash
# Generates deterministic CC0 lossless WAV and FLAC audio fixtures.
set -euo pipefail

out_dir="${1:-fixtures}"

for tool in ffmpeg flac python3; do
	if ! command -v "$tool" >/dev/null 2>&1; then
		echo "gen-lossless-fixtures: missing required tool: $tool" >&2
		exit 1
	fi
done

mkdir -p "$out_dir"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT

# Generate deterministic 1x1 RGB PNG cover art without timestamps or random metadata.
python3 - "$work/cover.png" <<'PY'
import struct
import sys
import zlib

def chunk(tag: bytes, data: bytes) -> bytes:
    return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)

ihdr = struct.pack(">IIBBBBB", 1, 1, 8, 2, 0, 0, 0)
idat = zlib.compress(b"\x00\x30\x90\xd0", level=9)
png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) + chunk(b"IDAT", idat) + chunk(b"IEND", b"")
with open(sys.argv[1], "wb") as f:
    f.write(png)
PY

# Generate deterministic PCM sources directly in Python so samples are bit-exact across platforms.
python3 - "$work" <<'PY'
import math
import os
import struct
import sys
import wave

work = sys.argv[1]

def write_wav(path: str, sr: int, ch: int, sampwidth: int, frames: int, fn, info=None):
    raw = bytearray()
    for i in range(frames):
        for c in range(ch):
            v = fn(i, c, sr)
            if sampwidth == 2:
                s = max(-32768, min(32767, int(round(v * 32767.0))))
                raw += struct.pack("<h", s)
            elif sampwidth == 3:
                s = max(-8388608, min(8388607, int(round(v * 8388607.0))))
                if s < 0:
                    s += 1 << 24
                raw += bytes((s & 0xFF, (s >> 8) & 0xFF, (s >> 16) & 0xFF))
    fmt = struct.pack("<HHIIHH", 1, ch, sr, sr * ch * sampwidth, ch * sampwidth, sampwidth * 8)
    body = bytearray(b"WAVE")
    body += b"fmt " + struct.pack("<I", len(fmt)) + fmt
    body += b"data" + struct.pack("<I", len(raw)) + raw
    if len(raw) & 1:
        body += b"\x00"
    if info:
        ib = bytearray(b"INFO")
        for k, val in info:
            enc = val.encode("utf-8") + b"\x00"
            ib += k.encode("ascii") + struct.pack("<I", len(enc)) + enc
            if len(enc) & 1:
                ib += b"\x00"
        body += b"LIST" + struct.pack("<I", len(ib)) + ib
        if len(ib) & 1:
            body += b"\x00"
    with open(path, "wb") as f:
        f.write(b"RIFF" + struct.pack("<I", len(body)) + body)

def dual_tone_stereo(i: int, c: int, sr: int) -> float:
    t = i / sr
    if c == 0:
        return 0.45 * math.sin(2.0 * math.pi * 440.0 * t) + 0.15 * math.sin(2.0 * math.pi * 1320.0 * t)
    return 0.40 * math.sin(2.0 * math.pi * 660.0 * t) + 0.10 * math.sin(2.0 * math.pi * 990.0 * t)

def rich_mono(i: int, _c: int, sr: int) -> float:
    t = i / sr
    return 0.5 * math.sin(2.0 * math.pi * 523.25 * t) + 0.2 * math.sin(2.0 * math.pi * 1046.5 * t)

def rich_stereo(i: int, c: int, sr: int) -> float:
    t = i / sr
    base = 0.35 * math.sin(2.0 * math.pi * 330.0 * t) + 0.15 * math.sin(2.0 * math.pi * 784.0 * t)
    diff = 0.12 * math.sin(2.0 * math.pi * 1175.0 * t) + 0.05 * math.cos(2.0 * math.pi * 1976.0 * t)
    return base + diff if c == 0 else base - diff

write_wav(
    os.path.join(work, "src-16-stereo.wav"),
    48000,
    2,
    2,
    72000,
    dual_tone_stereo,
    info=[
        ("INAM", "Bobine Reference PCM16 Stereo"),
        ("IART", "Bobine CC0"),
        ("IPRD", "Lossless Fixtures"),
    ],
)
write_wav(os.path.join(work, "src-24-mono.wav"), 44100, 1, 3, 66150, rich_mono)
write_wav(os.path.join(work, "src-16-mono.wav"), 44100, 1, 2, 66150, rich_mono)
write_wav(os.path.join(work, "src-24-mono-48k.wav"), 48000, 1, 3, 72000, rich_mono)
write_wav(os.path.join(work, "src-24-stereo-48k.wav"), 48000, 2, 3, 72000, rich_stereo)
PY

cp "$work/src-16-stereo.wav" "$out_dir/reference-pcm16-stereo.wav"
cp "$work/src-24-mono.wav" "$out_dir/reference-pcm24-mono.wav"

flac -s -f -8 \
	--seekpoint=0.5s \
	--tag="TITLE=Bobine Reference 16-bit Mono" \
	--tag="ARTIST=Bobine CC0" \
	--tag="ALBUM=Lossless Fixtures" \
	-o "$out_dir/reference-16bit-mono.flac" \
	"$work/src-16-mono.wav"

flac -s -f -8 \
	--seekpoint=0.5s \
	--tag="TITLE=Bobine Reference 16-bit Stereo" \
	--tag="ARTIST=Bobine CC0" \
	--tag="ALBUM=Lossless Fixtures" \
	--picture="3|image/png|Cover|1x1x24|$work/cover.png" \
	-o "$out_dir/reference-16bit-stereo.flac" \
	"$work/src-16-stereo.wav"

flac -s -f -8 \
	--seekpoint=0.5s \
	-o "$out_dir/reference-24bit-mono.flac" \
	"$work/src-24-mono-48k.wav"

flac -s -f -8 --best --mid-side --max-lpc-order=12 \
	--seekpoint=0.5s \
	-o "$out_dir/reference-24bit-stereo.flac" \
	"$work/src-24-stereo-48k.wav"

# Verify deterministic fixture set exists and report sizes.
for name in \
	reference-pcm16-stereo.wav \
	reference-pcm24-mono.wav \
	reference-16bit-mono.flac \
	reference-16bit-stereo.flac \
	reference-24bit-mono.flac \
	reference-24bit-stereo.flac; do
	test -s "$out_dir/$name"
done
