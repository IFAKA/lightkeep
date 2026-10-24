#!/bin/sh
# clips.sh OUTDIR [SCENE...] - clips of real play for the explainer site (build/clips, LK_DEV; build/worldrec for world_walk), H.264 yuv420p + a .jpg poster each.
# meadow_walk, night_torches, vista_turn: 8 s at 30 fps, 320x240 scaled 3x nearest-neighbour (960x720), crf 29.
# showreel: one 21.5 s take (seed 2), 640x480 (2x), crf 30, poster = frame 20.  world_walk: the 20 s walk of world.json (same run, frame n = tick n), 640x480, crf 30.
# Run from the repo root. world.json is written to OUTDIR too (the same run as world_walk).
set -e
out=${1:-clips}; mkdir -p "$out"; shift || true
scenes=${*:-meadow_walk night_torches vista_turn showreel world_walk}
make -s build/clips build/worldrec
enc() { # name scale crf poster_frame
  ffmpeg -y -loglevel error -f rawvideo -pix_fmt rgb24 -s 320x240 -r 30 -i "$out/$1.raw" \
    -vf "scale=$2:flags=neighbor,format=yuv420p" -c:v libx264 -crf $3 -preset slow -movflags +faststart "$out/$1.mp4"
  ffmpeg -y -loglevel error -i "$out/$1.mp4" -vf "select=eq(n\,$4)" -frames:v 1 -update 1 "$out/$1.jpg"
  rm "$out/$1.raw"
}
for sc in $scenes; do
  case $sc in
    showreel) build/clips showreel "$out/showreel.raw" 645 2 >/dev/null; enc showreel 640:480 30 20 ;;
    world_walk) build/worldrec "$out/world.json" 600 "$out/world_walk.raw" >/dev/null; enc world_walk 640:480 30 100 ;;
    *) build/clips $sc "$out/$sc.raw" 240 >/dev/null; enc $sc 960:720 29 60 ;;
  esac
done
ls -l "$out"
