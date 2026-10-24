#!/bin/sh
# clips.sh OUTDIR - three clips of real play for the explainer site (build/clips, LK_DEV): 8 s at 30 fps,
# 320x240 scaled 3x nearest-neighbour to 960x720, H.264 yuv420p, plus a .jpg poster each. Run from the repo root.
set -e
out=${1:-clips}; mkdir -p "$out"; make -s build/clips
for sc in meadow_walk night_torches vista_turn; do
  build/clips $sc "$out/$sc.raw" 240 >/dev/null
  ffmpeg -y -loglevel error -f rawvideo -pix_fmt rgb24 -s 320x240 -r 30 -i "$out/$sc.raw" \
    -vf "scale=960:720:flags=neighbor,format=yuv420p" -c:v libx264 -crf 29 -preset slow -movflags +faststart "$out/$sc.mp4"
  ffmpeg -y -loglevel error -i "$out/$sc.mp4" -vf "select=eq(n\,60)" -frames:v 1 -update 1 "$out/$sc.jpg"
  rm "$out/$sc.raw"
done
ls -l "$out"
