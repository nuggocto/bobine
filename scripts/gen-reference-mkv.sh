#!/usr/bin/env bash
# Generates the redistributable CC0 reference film fixture.
set -euo pipefail

out="${1:-fixtures/reference-h264-aac.mkv}"

for tool in ffmpeg ffprobe; do
	if ! command -v "$tool" >/dev/null 2>&1; then
		echo "gen-reference-mkv: missing required tool: $tool" >&2
		exit 1
	fi
done

mkdir -p "$(dirname "$out")"
tmp="${out}.tmp.$$"
trap 'rm -f "$tmp"' EXIT

# Flashes sit 200 ms after keyframes at 1, 5 and 9 s so seeks must decode B-frames forward.
video_filter="color=c=0x202020:s=320x180:r=30:d=10,format=yuv420p,setsar=1,"
video_filter+="drawbox=x=0:y=0:w=iw:h=ih:color=white:t=fill:"
video_filter+="enable='between(t,1.19,1.255)+between(t,5.19,5.255)+between(t,9.19,9.255)'"

bursts="between(t,1.200,1.350)+between(t,5.200,5.350)+between(t,9.200,9.350)"
audio_filter="aevalsrc='if($bursts,0.5*sin(2*PI*1000*t),0)':s=48000:d=10:c=stereo"

ffmpeg -nostdin -y -hide_banner -loglevel error \
	-fflags +bitexact \
	-f lavfi -i "$video_filter" \
	-f lavfi -i "$audio_filter" \
	-map 0:v:0 -map 1:a:0 \
	-c:v libx264 -profile:v high -level:v 3.0 -pix_fmt yuv420p \
	-preset medium -crf 26 -bf 2 -g 30 -keyint_min 30 -sc_threshold 0 \
	-x264-params "no-mbtree=1:threads=1:sliced-threads=0:colorprim=bt709:transfer=bt709:colormatrix=bt709" \
	-color_primaries bt709 -color_trc bt709 -colorspace bt709 -color_range tv \
	-c:a aac -profile:a aac_low -b:a 96k -ar 48000 -ac 2 \
	-t 10 \
	-map_metadata -1 \
	-fflags +bitexact -flags:v +bitexact -flags:a +bitexact \
	-metadata title="Bobine Reference Film (CC0)" \
	-f matroska "$tmp"

mv -f "$tmp" "$out"
echo "wrote $out"
