#!/bin/sh
# clips.sh OUTDIR [SCENE...] - clips of real play for the explainer site (build/clips, LK_DEV; build/worldrec for world_walk), H.264 yuv420p + a .jpg poster each.
# meadow_walk, night_torches, vista_turn: 8 s at 30 fps, 320x240 scaled 3x nearest-neighbour (960x720), crf 29.
# showreel: one 30 s take (seed 2; shadows, day to night, torchlight, storm, aurora, far view, cave), 640x480 (2x), crf 30, poster = frame 20 (the first chapter: the page's static poster).  world_walk: the 20 s walk of world.json (same run, frame n = tick n), 640x480, crf 30.
# showreel_flow: the showreel as one 45.5 s flight over one place, no swap and no teleport (hal_clips.c); written as showreel.mp4, chapters by hand in its showreel.json.
# showreel_oneshot: the showreel as one 35 s shot (swaps hidden in crane moves, see hal_clips.c); written as showreel.mp4/.jpg, so run it instead of showreel; chapters in web/public/data/clips/showreel.json.
# Story clips (name them to make them; not in the default list, so the clips above stay as they are), all 640x480 at 30 fps, crf 30, poster = a frame of the finished moment:
#   build_town (seed 4242): a hut raised with the game's own placing, 39 presses of L.  defend_night (seed 1, night 3): the dev camp with a torch at each of its 8 ways in, the first siege hunter in sight.
#   wildlife (seed 23, climate zone 1, eased heading): a spring morning on a wet wood's meadow, the first grazer in sight.  title: the real title screen, 6 s.  (hal_clips.c header)
#   raft (160 frames; the raft laid, boarded, ridden over a lake), fish (210; a cast, the bite, the fight, the catch), hunter_night (180; a night hunter comes in from the dark and is fought off with a gem sword),
#   craft (200; the crafting table's screen, the cursor to the iron sword and the iron pickaxe, both made): trailer clips, 640x480, crf 30, the stderr line says what the clip shows.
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
    showreel) build/clips showreel "$out/showreel.raw" 900 2 >/dev/null; enc showreel 640:480 30 20 ;;
    showreel_oneshot) build/clips showreel_oneshot "$out/showreel.raw" 1050 2 >/dev/null; enc showreel 640:480 30 20 ;;   # the same take with no cut (35 s), written as showreel.mp4: the name the site loads
    showreel_flow) build/clips showreel_flow "$out/showreel.raw" 1365 2 >/dev/null; enc showreel 640:480 30 20 ;;   # one place, one flight (45.5 s), written as showreel.mp4
    world_walk) build/worldrec "$out/world.json" 600 "$out/world_walk.raw" >/dev/null; enc world_walk 640:480 30 100 ;;
    build_town) build/clips build_town "$out/build_town.raw" 62 4242 2>&1 >/dev/null | tail -1; enc build_town 640:480 30 255 ;;
    defend_night) build/clips defend_night "$out/defend_night.raw" 0 1 3 2>&1 >/dev/null | tail -1; enc defend_night 640:480 30 120 ;;
    wildlife) CLIPS_N=240 build/clips wildlife "$out/wildlife.raw" 240 23 1 2>&1 >/dev/null | tail -1; enc wildlife 640:480 30 70 ;;
    raft) build/clips raft "$out/raft.raw" 160 2>&1 >/dev/null | tail -1; enc raft 640:480 30 100 ;;
    fish) build/clips fish "$out/fish.raw" 210 2>&1 >/dev/null | tail -1; enc fish 640:480 30 150 ;;
    hunter_night) build/clips hunter_night "$out/hunter_night.raw" 180 2>&1 >/dev/null | tail -1; enc hunter_night 640:480 30 90 ;;
    craft) build/clips craft "$out/craft.raw" 200 2>&1 >/dev/null | tail -1; enc craft 640:480 30 110 ;;
    title) build/clips title "$out/title.raw" 180; enc title 640:480 30 60; ffmpeg -y -loglevel error -i "$out/title.jpg" "$out/title.png" ;;
    *) build/clips $sc "$out/$sc.raw" 240 >/dev/null; enc $sc 960:720 29 60 ;;
  esac
done
ls -l "$out"
