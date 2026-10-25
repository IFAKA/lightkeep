#!/bin/bash
# speed.sh - how long the build takes: wall and CPU (user+sys) seconds per step, one line out, log in build/log/speed.log.
# usage: ./speed.sh [--fresh] [--check] [--measure] [--save] [--vs-base]
#   (no flag)  incremental only: touch one .c, rebuild the game and the check binaries
#   --fresh    first, build in a throwaway copy of the tracked files with an empty build dir (the cold-lane cost):
#              sdl-lk, the Pico model (picoplay-photos.elf + pico-play), the check binaries
#   --check    also time `make test-lk` with NOCACHE=1 (every check runs), then again with the pass cache (all cached)
#   --measure  also time the measuring tools: prof.sh walk after touching one .c (elfs rebuild), prof.sh walk again (warm),
#              scenes.sh walk warm, build/gencost, make pico-kyan (run, then cached)
#   --save     write the numbers to speed.base (tracked; commit it so they survive)
#   --vs-base  compare with speed.base: prints FAIL and exits 1 if a step's CPU is over 20% (and 1 s) slower
# The machine is shared: CPU seconds are steadier than wall seconds, but repeat a surprising number.
# ccache warm or cold matters: the numbers are only comparable at the same cache state .
cd "$(dirname "$0")" || exit 1
ROOT=$PWD; FRESH=0; CHECK=0; MEAS=0; SAVE=0; VS=0
for a in "$@"; do case $a in --fresh) FRESH=1;; --check) CHECK=1;; --measure) MEAS=1;; --save) SAVE=1;; --vs-base) VS=1;;
  *) echo "usage: $0 [--fresh] [--check] [--measure] [--save] [--vs-base]"; exit 2;; esac; done
LOG=$ROOT/build/log/speed.log; mkdir -p "$ROOT/build/log"; : > "$LOG"
RES=$(mktemp)
W=$ROOT
if [ $FRESH = 1 ]; then
  W=$(mktemp -d /tmp/speed.XXXXXX)
  git ls-files -z | tar --null -T - -cf - | tar -xf - -C "$W"     # tracked files, as they are now (edits included)
  trap 'rm -rf "$W"' EXIT
fi
# step NAME CMD...: runs CMD in $W, appends "NAME wall cpu" to $RES
step() {
  local n=$1; shift; local t; t=$(mktemp)
  ( cd "$W" && /usr/bin/time -p "$@" ) >> "$LOG" 2> "$t"; local rc=$?
  cat "$t" >> "$LOG"
  awk -v n="$n" '/^real/{r=$2} /^user/{u=$2} /^sys/{s=$2} END{printf "%s %.1f %.1f\n", n, r, u+s}' "$t" >> "$RES"
  rm -f "$t"
  [ $rc = 0 ] || { echo "speed: step $n failed (see $LOG)"; exit 1; }
}
N=$(sysctl -n hw.ncpu 2>/dev/null || echo 4)
if [ $FRESH = 1 ]; then
  step fresh_sdl     make -s -j$N sdl-lk
  step fresh_pico    make -s -j$N build/picoplay-photos.elf build/pico-play
  step fresh_checks  make -s -j$N build-lk
fi
( cd "$W" && make -s -j$N sdl-lk build-lk >/dev/null 2>&1 )          # make sure all is built before the incremental step
touch "$W/games/lightkeep/fish.c"
step incr_one_c    make -s -j$N sdl-lk build-lk
[ $CHECK = 1 ] && step test_lk env NOCACHE=1 make -s test-lk
[ $CHECK = 1 ] && step test_lk_warm make -s test-lk                  # with the pass cache the checks just filled
if [ $MEAS = 1 ]; then
  touch "$W/games/lightkeep/fish.c"
  step prof_walk_cold ./prof.sh walk
  step prof_walk_warm ./prof.sh walk
  step scenes_walk    ./scenes.sh walk
  step gencost        make -s build/gencost
  step kyan_pico_run  env NOCACHE=1 make -s pico-kyan                # scenes-kyan + cpu-kyan, both really run, side by side (the .elf files are built)
  step kyan_pico_hit  make -s pico-kyan                              # the same again: answered from the cache
fi
echo "load $(uptime | sed 's/.*averages*: //')" >> "$LOG"
OUT=$(awk '{printf "%s=%.0fs wall/%.0fs cpu  ", $1,$2,$3}' "$RES")
BASE=$ROOT/speed.base; RC=0
if [ $SAVE = 1 ]; then cp "$RES" "$BASE"; OUT="$OUT[saved to speed.base]"; fi
if [ $VS = 1 ]; then
  [ -f "$BASE" ] || { echo "speed: no speed.base (run --save first)"; exit 1; }
  BAD=$(awk 'NR==FNR{bc[$1]=$3; bw[$1]=$2; next} ($1 in bc) && $3 > bc[$1]*1.2 && $3-bc[$1] > 1 {printf "%s(cpu %.0fs vs base %.0fs) ", $1,$3,bc[$1]}' "$BASE" "$RES")
  if [ -n "$BAD" ]; then OUT="FAIL slower than base: $BAD| $OUT"; RC=1; else OUT="PASS vs base: $OUT"; fi
fi
echo "speed: $OUT"; cat "$RES" >> "$LOG"; rm -f "$RES"
exit $RC
