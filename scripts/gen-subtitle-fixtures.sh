#!/usr/bin/env bash
# Original dialogue and generated fixtures are dedicated to the public domain under CC0.
set -euo pipefail

out_dir="${1:-fixtures}"
mkdir -p "$out_dir"
tmp=$(mktemp -d "$out_dir/.subtitles.XXXXXX")
trap 'rm -rf "$tmp"' EXIT

cat > "$tmp/reference-subtitles.srt" <<'SRT'
1
00:00:00,300 --> 00:00:01,000
<i>Où es-tu ?</i>

2
00:00:01,200 --> 00:00:03,700
On se retrouve sur le <b>quai</b> du café ?

3
00:00:03,000 --> 00:00:04,500
次の駅で待って

4
00:00:05,000 --> 00:00:07,500
Je devrais être là à temps.
SRT

cat > "$tmp/reference-subtitles.vtt" <<'VTT'
WEBVTT Bobine CC0

NOTE Original dialogue for subtitle tests.

early
00:00.300 --> 00:01.000 line:0 align:center
<v Lucie><i>Où es-tu ?</i></v>

00:01.200 --> 00:03.700 line:90% align:start
<v Léon>On se retrouve sur le <b>quai</b> du café ?</v>

00:03.000 --> 00:04.500 line:10% align:end
<v Aki>次の駅で待って</v>

00:00:05.000 --> 00:00:07.500
Je devrais être là à temps.
VTT

cat > "$tmp/header" <<'ASS'
[Script Info]
Title: Bobine (CC0)
ScriptType: v4.00+
PlayResX: 320
PlayResY: 180

[V4+ Styles]
Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding
Style: Default,Sans,16,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,1,0,2,10,10,10,1
Style: Reply,Sans,16,&H0080C0FF,&H000000FF,&H00000000,&H00000000,0,-1,0,0,100,100,0,0,1,1,0,8,10,10,10,1

[Events]
Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text
ASS
cp "$tmp/header" "$tmp/fr.ass"
cp "$tmp/header" "$tmp/ja.ass"

cat >> "$tmp/fr.ass" <<'ASS'
Dialogue: 0,0:00:00.30,0:00:01.00,Reply,,0,0,0,,Où es-tu ?
Dialogue: 0,0:00:01.20,0:00:03.70,Default,,0,0,0,,On se retrouve sur le {\b1}quai{\b0} du café ?
Dialogue: 0,0:00:03.00,0:00:04.50,Reply,,0,0,0,,{\move(20,30,40,50)}Je suis déjà là !
Dialogue: 0,0:00:05.00,0:00:07.50,Default,,0,0,0,,{\k20}Je devrais être là\Nà temps.
ASS
cat >> "$tmp/ja.ass" <<'ASS'
Dialogue: 0,0:00:00.30,0:00:01.00,Default,,0,0,0,,どこ？
Dialogue: 0,0:00:01.20,0:00:03.70,Reply,,0,0,0,,次の駅で待って
Dialogue: 0,0:00:03.00,0:00:04.50,Default,,0,0,0,,もう着いたよ！
Dialogue: 0,0:00:05.00,0:00:07.50,Reply,,0,0,0,,間に合うよ。
ASS

ffmpeg -nostdin -hide_banner -loglevel error \
    -i fixtures/reference-h264-aac.mkv -i "$tmp/fr.ass" -i "$tmp/ja.ass" \
    -map 0:v:0 -map 0:a:0 -map 1:s:0 -map 2:s:0 -c copy \
    -map_metadata -1 -fflags +bitexact -metadata title="Bobine Subtitles (CC0)" \
    -metadata:s:s:0 language=fre -metadata:s:s:0 title=Français \
    -metadata:s:s:1 language=jpn -metadata:s:s:1 title=日本語 \
    "$tmp/reference-h264-aac-ass.mkv"

for file in reference-subtitles.srt reference-subtitles.vtt reference-h264-aac-ass.mkv; do
    mv -f "$tmp/$file" "$out_dir/$file"
done
