#!/usr/bin/env bash
# Generates the redistributable CC0 MP4 media fixtures.
set -euo pipefail

out_dir="${1:-fixtures}"

for tool in ffmpeg ffprobe; do
	if ! command -v "$tool" >/dev/null 2>&1; then
		echo "gen-media-fixtures: missing required tool: $tool" >&2
		exit 1
	fi
done

mkdir -p "$out_dir"
trap 'rm -f "$out_dir"/*.tmp."$$"' EXIT

# Flashes sit 200 ms after keyframes at 1 and 4 s so seeks must decode B-frames forward.
video_filter="color=c=0x202020:s=320x180:r=30:d=6,format=yuv420p,setsar=1,"
video_filter+="drawbox=x=0:y=0:w=iw:h=ih:color=white:t=fill:"
video_filter+="enable='between(t,1.19,1.255)+between(t,4.19,4.255)'"

bursts="between(t,1.200,1.350)+between(t,4.200,4.350)"
audio_filter="aevalsrc='if($bursts,0.5*sin(2*PI*1000*t),0)':s=48000:d=6:c=stereo"

tmp="$out_dir/reference-h264-aac.mp4.tmp.$$"
ffmpeg -nostdin -y -hide_banner -loglevel error \
	-fflags +bitexact \
	-f lavfi -i "$video_filter" \
	-f lavfi -i "$audio_filter" \
	-map 0:v:0 -map 1:a:0 \
	-c:v libx264 -profile:v high -level:v 3.0 -pix_fmt yuv420p \
	-preset medium -crf 26 -bf 2 -g 30 -keyint_min 30 -sc_threshold 0 \
	-x264-params "no-mbtree=1:threads=1:sliced-threads=0:colorprim=bt709:transfer=bt709:colormatrix=bt709" \
	-color_primaries bt709 -color_trc bt709 -colorspace bt709 -color_range tv \
	-c:a aac -profile:a aac_low -b:a 48k -ar 48000 -ac 2 \
	-t 6 \
	-map_metadata -1 \
	-fflags +bitexact -flags:v +bitexact -flags:a +bitexact \
	-metadata title="Bobine Reference Film (CC0)" \
	-movflags +faststart -f mp4 "$tmp"
mv -f "$tmp" "$out_dir/reference-h264-aac.mp4"
echo "wrote $out_dir/reference-h264-aac.mp4"

silent_tmp="$out_dir/silent15.mp4.tmp.$$"
tail_tmp="$out_dir/tail15.mp4.tmp.$$"
tmp="$out_dir/tail15dual.mp4.tmp.$$"
ffmpeg -nostdin -y -hide_banner -loglevel error \
	-f lavfi -i 'testsrc2=s=320x180:r=30:d=1.5' \
	-c:v libx264 -bf 0 -g 30 -pix_fmt yuv420p -an -f mp4 "$silent_tmp"
ffmpeg -nostdin -y -hide_banner -loglevel error \
	-i "$silent_tmp" -t 0.6 -i "$out_dir/reference-h264-aac.mp4" \
	-map 0:v -map 1:a -c copy -f mp4 "$tail_tmp"
ffmpeg -nostdin -y -hide_banner -loglevel error \
	-i "$tail_tmp" -i "$out_dir/reference-h264-aac.mp4" \
	-map 0:v -map 0:a -map 1:a -c copy -f mp4 "$tmp"
rm -f "$silent_tmp" "$tail_tmp"
mv -f "$tmp" "$out_dir/tail15dual.mp4"
echo "wrote $out_dir/tail15dual.mp4"

video_filter="color=c=0x202020:s=320x180:r=30:d=4,format=yuv420p,setsar=1"
eng_audio="aevalsrc='0.5*sin(2*PI*1000*t)':s=48000:d=4:c=stereo"
fra_audio="aevalsrc='0.5*sin(2*PI*500*t)':s=44100:d=4:c=stereo"

tmp="$out_dir/multi-audio-mixed-sr.mp4.tmp.$$"
ffmpeg -nostdin -y -hide_banner -loglevel error \
	-fflags +bitexact \
	-f lavfi -i "$video_filter" \
	-f lavfi -i "$eng_audio" \
	-f lavfi -i "$fra_audio" \
	-map 0:v:0 -map 1:a:0 -map 2:a:0 \
	-c:v libx264 -profile:v high -level:v 3.0 -pix_fmt yuv420p \
	-preset medium -crf 26 -bf 2 -g 30 -keyint_min 30 -sc_threshold 0 \
	-x264-params "no-mbtree=1:threads=1:sliced-threads=0" \
	-c:a aac -profile:a aac_low -b:a 48k \
	-ar:a:0 48000 -ar:a:1 44100 -ac 2 \
	-t 4 \
	-map_metadata -1 \
	-fflags +bitexact -flags:v +bitexact -flags:a +bitexact \
	-metadata:s:a:0 language=eng \
	-metadata:s:a:1 language=fra \
	-movflags +faststart -f mp4 "$tmp"
mv -f "$tmp" "$out_dir/multi-audio-mixed-sr.mp4"
echo "wrote $out_dir/multi-audio-mixed-sr.mp4"

video_filter="smptebars=s=320x180:r=30:d=3,format=yuv420p,setsar=1"

tmp="$out_dir/silent-h264.mp4.tmp.$$"
ffmpeg -nostdin -y -hide_banner -loglevel error \
	-fflags +bitexact \
	-f lavfi -i "$video_filter" \
	-map 0:v:0 \
	-c:v libx264 -profile:v high -level:v 3.0 -pix_fmt yuv420p \
	-preset medium -crf 26 -bf 2 -g 30 -keyint_min 30 -sc_threshold 0 \
	-x264-params "no-mbtree=1:threads=1:sliced-threads=0" \
	-an -t 3 \
	-map_metadata -1 \
	-fflags +bitexact -flags:v +bitexact \
	-movflags +faststart -f mp4 "$tmp"
mv -f "$tmp" "$out_dir/silent-h264.mp4"
echo "wrote $out_dir/silent-h264.mp4"

# 15 fps for the first 1.5 s, then 30 fps, giving VFR stts deltas.
video_filter="color=c=0x102040:s=320x180:r=30:d=3,format=yuv420p,"
video_filter+="drawbox=x=0:y=0:w=60:h=180:color=0xfff000:t=fill,setsar=1"

raw="$out_dir/rotated-90-vfr.raw.tmp.$$"
tmp="$out_dir/rotated-90-vfr.mp4.tmp.$$"
ffmpeg -nostdin -y -hide_banner -loglevel error \
	-fflags +bitexact \
	-f lavfi -i "$video_filter" \
	-vf "select='if(lt(t,1.5),not(mod(n,2)),1)'" -fps_mode vfr \
	-c:v libx264 -profile:v high -level:v 3.0 -pix_fmt yuv420p \
	-preset medium -crf 26 -bf 0 -g 30 -keyint_min 30 -sc_threshold 0 \
	-x264-params "no-mbtree=1:threads=1:sliced-threads=0" \
	-an -t 3 \
	-map_metadata -1 \
	-fflags +bitexact -flags:v +bitexact \
	-movflags +faststart -f mp4 "$raw"

# -display_rotation is counter-clockwise; -90 writes tkhd a=0 b=+65536 c=-65536 d=0,
# a 90-degree clockwise display rotation.
ffmpeg -nostdin -y -hide_banner -loglevel error \
	-fflags +bitexact \
	-display_rotation:v:0 -90 -i "$raw" \
	-map 0 -c copy \
	-map_metadata -1 \
	-fflags +bitexact -flags:v +bitexact \
	-movflags +faststart -f mp4 "$tmp"
rm -f "$raw"
mv -f "$tmp" "$out_dir/rotated-90-vfr.mp4"
echo "wrote $out_dir/rotated-90-vfr.mp4"
