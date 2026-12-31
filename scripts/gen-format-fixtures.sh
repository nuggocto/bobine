#!/usr/bin/env bash
# Generates deterministic CC0 media fixtures for extended container and codec tests.
set -euo pipefail

export LC_ALL=C
export LANG=C

out_dir="${1:-fixtures}"

if ! command -v ffmpeg >/dev/null 2>&1; then
	echo "gen-format-fixtures: missing required tool: ffmpeg" >&2
	exit 1
fi

mkdir -p "$out_dir"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT

# Build a deterministic 1.5s video + stereo audio source so every run produces identical inputs.
ffmpeg -hide_banner -loglevel error -y \
	-f lavfi -i "testsrc2=size=320x180:rate=24:duration=1.5" \
	-f lavfi -i "sine=frequency=440:sample_rate=48000:duration=1.5" \
	-f lavfi -i "sine=frequency=660:sample_rate=48000:duration=1.5" \
	-filter_complex "[1:a][2:a]amerge=inputs=2[a]" \
	-map 0:v -map "[a]" \
	-threads 1 \
	-fflags +bitexact -flags:v +bitexact -flags:a +bitexact \
	-c:v rawvideo -pix_fmt yuv420p \
	-c:a pcm_s16le -ar 48000 \
	"$work/src.nut"

ffmpeg -hide_banner -loglevel error -y \
	-i "$work/src.nut" \
	-map 0:a -vn \
	-threads 1 \
	-fflags +bitexact -flags:a +bitexact \
	-c:a pcm_s16le -ar 48000 \
	"$work/src.wav"

# 1. HEVC Main 8-bit 4:2:0 + AAC stereo in MKV.
ffmpeg -hide_banner -loglevel error -y \
	-i "$work/src.nut" \
	-threads 1 -map_metadata -1 \
	-fflags +bitexact -flags:v +bitexact -flags:a +bitexact \
	-c:v libx265 -preset ultrafast -pix_fmt yuv420p -g 24 \
	-x265-params "log-level=error:pools=none:frame-threads=1:wpp=0:crf=28:keyint=24:min-keyint=24:scenecut=0:bframes=0:repeat-headers=1" \
	-c:a aac -b:a 96k -ar 48000 -ac 2 \
	"$out_dir/reference-hevc-aac.mkv"

# 2. VP9 + Opus stereo in WebM.
ffmpeg -hide_banner -loglevel error -y \
	-i "$work/src.nut" \
	-threads 1 -map_metadata -1 \
	-fflags +bitexact -flags:v +bitexact -flags:a +bitexact \
	-c:v libvpx-vp9 -pix_fmt yuv420p -b:v 0 -crf 36 -deadline realtime -cpu-used 8 -g 24 -row-mt 0 \
	-c:a libopus -b:a 64k -ar 48000 -ac 2 \
	"$out_dir/reference-vp9-opus.webm"

# 3. AV1 + Opus stereo in WebM.
ffmpeg -hide_banner -loglevel error -y \
	-i "$work/src.nut" \
	-threads 1 -map_metadata -1 \
	-fflags +bitexact -flags:v +bitexact -flags:a +bitexact \
	-c:v libaom-av1 -pix_fmt yuv420p -b:v 0 -crf 38 -cpu-used 8 -usage realtime -g 24 -row-mt 0 -tiles 1x1 \
	-c:a libopus -b:a 64k -ar 48000 -ac 2 \
	"$out_dir/reference-av1-opus.webm"

# 4. MJPEG + PCM 16-bit stereo in AVI.
ffmpeg -hide_banner -loglevel error -y \
	-i "$work/src.nut" \
	-threads 1 -map_metadata -1 \
	-fflags +bitexact -flags:v +bitexact -flags:a +bitexact \
	-c:v mjpeg -q:v 8 -pix_fmt yuvj420p \
	-c:a pcm_s16le -ar 48000 -ac 2 \
	"$out_dir/reference-mjpeg-pcm.avi"

# 5. FFV1 v3 8-bit 4:2:0 2x2 CRC intra + PCM 16-bit stereo in MKV.
ffmpeg -hide_banner -loglevel error -y \
	-i "$work/src.nut" \
	-threads 1 -map_metadata -1 \
	-fflags +bitexact -flags:v +bitexact -flags:a +bitexact \
	-c:v ffv1 -level 3 -g 1 -coder 0 -context 0 -slices 4 -slicecrc 1 -pix_fmt yuv420p \
	-c:a pcm_s16le -ar 48000 -ac 2 \
	"$out_dir/reference-ffv1-pcm.mkv"

# 6. MP3 48 kHz stereo with ID3v2 tags and Xing/Info header.
ffmpeg -hide_banner -loglevel error -y \
	-i "$work/src.wav" \
	-threads 1 -map_metadata -1 \
	-fflags +bitexact -flags:a +bitexact \
	-c:a libmp3lame -q:a 5 -ar 48000 -ac 2 -write_xing 1 -id3v2_version 3 \
	-metadata "title=Bobine Reference MP3" \
	-metadata "artist=Bobine CC0" \
	-metadata "album=Format Fixtures" \
	"$out_dir/reference-stereo.mp3"

# 7. Ogg Vorbis 48 kHz stereo with Vorbis comments.
ffmpeg -hide_banner -loglevel error -y \
	-i "$work/src.wav" \
	-threads 1 -map_metadata -1 \
	-fflags +bitexact -flags:a +bitexact \
	-c:a libvorbis -q:a 3 -ar 48000 -ac 2 \
	-serial_offset 1 \
	-metadata "TITLE=Bobine Reference Ogg Vorbis" \
	-metadata "ARTIST=Bobine CC0" \
	-metadata "ALBUM=Format Fixtures" \
	"$out_dir/reference-stereo.ogg"

# 8. Ogg Opus 48 kHz stereo with nonzero pre_skip and OpusTags.
ffmpeg -hide_banner -loglevel error -y \
	-i "$work/src.wav" \
	-threads 1 -map_metadata -1 \
	-fflags +bitexact -flags:a +bitexact \
	-c:a libopus -b:a 64k -ar 48000 -ac 2 \
	-serial_offset 1 \
	-metadata "TITLE=Bobine Reference Ogg Opus" \
	-metadata "ARTIST=Bobine CC0" \
	-metadata "ALBUM=Format Fixtures" \
	"$out_dir/reference-stereo.opus"

# 9. MP3 48 kHz stereo 32 kbps CBR with 64 kbps LAME Info frame (bit-reservoir & fallback tests).
ffmpeg -hide_banner -loglevel error -y \
	-i "$work/src.wav" \
	-threads 1 \
	-fflags +bitexact -flags:a +bitexact \
	-c:a libmp3lame -b:a 32k -ar 48000 -ac 2 \
	"$out_dir/reference-cbr32.mp3"

# 10. MP3 48 kHz stereo 32 kbps CBR untagged (no ID3v2, no Xing/Info header).
ffmpeg -hide_banner -loglevel error -y \
	-i "$work/src.wav" \
	-threads 1 \
	-fflags +bitexact -flags:a +bitexact \
	-write_xing 0 -id3v2_version 0 \
	-c:a libmp3lame -b:a 32k -ar 48000 -ac 2 \
	"$out_dir/reference-cbr32-untagged.mp3"

# 11. Ogg Vorbis 48 kHz stereo high-quality (-q:a 9) for >255-byte multi-page packet tests.
ffmpeg -hide_banner -loglevel error -y \
	-i "$work/src.wav" \
	-threads 1 \
	-fflags +bitexact -flags:a +bitexact \
	-c:a libvorbis -q:a 9 -ar 48000 -ac 2 \
	-serial_offset 1 \
	"$out_dir/reference-vorbis-q9.ogg"

# 12. VP9 + 2.5 ms Opus stereo in WebM (120-sample Opus frame grid tests).
ffmpeg -hide_banner -loglevel error -y \
	-i "$out_dir/reference-vp9-opus.webm" \
	-threads 1 \
	-fflags +bitexact -flags:a +bitexact \
	-c:v copy -c:a libopus -frame_duration 2.5 \
	"$out_dir/reference-vp9-opus25.webm"
