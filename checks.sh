#!/bin/sh
# checks.sh - LIGHTKEEP's checks (make test-lk builds them, then runs this): longest first, one per core, one line each.
# usage: ./checks.sh [name...]   (default: all; NOCACHE=1 runs even what the cache already passed)
#
# Each check runs with a clean environment (no knobs leak in: KIT, GLANCE, ...), and the test hosts use a
# simulated date and fixed seeds, so a check's result depends only on its binaries and its command line.
# A pass is cached under the hash of exactly those (lint: of the sources it reads); same hash, same result,
# so it is not run again. A failure is never cached. Full output: build/log/<name>.log
cd "$(dirname "$0")" || exit 1
# The pass cache is shared by all lanes (the binaries are byte-identical across worktrees, see speed.sh): a new lane
# reruns only the checks whose binaries differ from every earlier pass. LK_CHECK_CACHE=dir moves it.
L=build/log; C=${LK_CHECK_CACHE:-$HOME/.cache/lk-checks}; T=build/out
mkdir -p $L $C $T

# name, then the command (a shell line)
CHECKS='
lint     games/lightkeep/lint-ui.sh
balance  build/balance | tail -1
keepsbal build/balance --keeps | tail -1 | grep PASS
seed1    build/headless-lk 3000 1
seed2    build/headless-lk 3000 2 > /dev/null && echo "seed 2 ok"
seed3    build/headless-lk 3000 3 > /dev/null && echo "seed 3 ok"
night4   build/headless-lk-night 6000 4 | head -1
night5   build/headless-lk-night 6000 5 | head -1
shots    build/shots build/out/shots | tail -1
caves    build/caves | tail -2
doors    build/doors
hotelgen build/hotelgen
hotelmind build/hotelmind
hotelflow build/hotelflow
hotelkeys build/hotelkeys
hotellook build/hotellook
hotelrun build/hotelrun
hotelteam build/hotelteam
hotelcrew build/hotelcrew
hotelnet build/hotelnet
hotelpair build/hotelpair
light    build/light | tail -3
grave    build/grave
title    build/title
gov      for s in still walk turn tree heavy; do build/gov $s || exit 1; done; echo gov: 5 scenes hold the budget
chunk    for s in 7 10 14; do CHUNK_CAVE=1 CHUNK_SEED=$s build/chunkcave walkturn 200 >/dev/null || { echo chunk: sky in a cave world $s; exit 1; }; CHUNK_MOOD=8 CHUNK_CAVE=1 CHUNK_SEED=$s build/chunkcave walkturn 200 >/dev/null || { echo chunk: far ground lit in a cave world $s; exit 1; }; done; if CHUNK_CAVEOLD=1 CHUNK_MOOD=8 CHUNK_CAVE=1 CHUNK_SEED=14 build/chunkcave walkturn 200 >/dev/null; then echo chunk: the lit-far-ground check passed the old look; exit 1; fi; for s in walkdiag flyturn; do build/chunk $s 300 || exit 1; CHUNK_FAROFF=1 build/chunk $s 300 >/dev/null || exit 1; done; if CHUNK_FAROFF=1 CHUNK_FOG56=1 build/chunk flyturn 300 >/dev/null; then echo chunk: the hard-edge check passed the old far-off look; exit 1; fi; echo chunk: no hole ahead in a walk or a flight, no hard ground/sky edge with the far view on or off, no sky ray in a whole cave, no far ground lit from under rock in a cave with a shaft in reach, build/chunkcave
govnight build/gov-night still
places   build/places
marker   build/marker | tail -1
arrive   build/arrive
names    build/names | tail -1
grid     build/grid build/out/grid | tail -1
shell    build/shell 0 | tail -3
shell2   build/shell 1 | tail -3
wonders  build/wonders
diary    build/diary build/out/diary.bin && build/report build/out/diary.bin | head -3
trail    build/trail build/out/trail.bin
alloc    build/alloc | tail -1
night    build/night
craft    build/craft
tiles    build/tiles | tail -1 | grep PASS
sound    build/sound
whole    build/whole build/out/whole | tail -1
pets     build/pets
food     build/food | tail -1 | grep PASS
hunger   build/hunger build/out/hunger
fish     build/fish
otter    build/otter
lives    build/lives
dark     build/dark | tail -1 | grep PASS
lands    build/dark --lands | tail -1 | grep PASS
keeps    build/keeps
climate  build/climate
body     build/body
wild     build/wild
life     build/life
kinds    build/kinds
fauna    build/fauna
flora    build/flora
bodies   build/bodies
hunt     build/hunt
slots    build/slots
harm     build/harm
loop     build/loop
floor    build/floor
storm    build/storm
water    build/water
air      build/air
moon     build/moon
bow      build/bow
eclipse  build/eclipse
aurora   build/aurora
plants   build/plants
trees    build/trees
seasons  build/seasons
walk     build/walk
chain    build/chain
soil     build/soil
marches  build/marches
'

key() {   # $1: the command; prints the hash of it and of everything it runs or reads
    { echo "$1"
      for b in $(echo "$1" | grep -oE 'build/[a-z-]+' | grep -v '^build/out' | sort -u); do shasum "$b"; done
      case $1 in *lint-ui.sh*) cat games/lightkeep/lint-ui.sh games/lightkeep/*.c;; esac
    } | shasum | cut -c1-16
}

one() {   # $1: a check's name: runs it, or takes its cached pass, into build/log/NAME.log and .rc
    name=$1
    cmd=$(echo "$CHECKS" | awk -v n="$name" '$1 == n { sub(/^[^ ]+ +/, ""); print; exit }')
    k=$(key "$cmd")
    if [ -z "$NOCACHE" ] && [ -f "$C/$k" ]; then
        cp "$C/$k" "$L/$name.log"; echo cached > "$L/$name.rc"
    else
        t0=$(date +%s)                                      # pipefail: a check piped to tail fails as itself
        env -i PATH="$PATH" HOME="$HOME" sh -c "set -o pipefail; $cmd" > "$L/$name.log" 2>&1
        rc=$?
        t=$(( $(date +%s) - t0 ))
        echo "$rc ${t}s" > "$L/$name.rc"; echo "$t" > "$C/t.$name"   # its time: the next run starts it in order
        [ $rc = 0 ] && { cp "$L/$name.log" "$C/.$k.$$" && mv "$C/.$k.$$" "$C/$k"; }   # whole file or none: lanes share this dir
    fi
}
[ "$1" = --one ] && { one "$2"; exit 0; }

# The checks asked for, longest first by their last time (one never timed counts as long), one per core at
# most: the long ones start at once and the short ones fill the cores round them, so the run ends with the
# longest check, not with whichever started last on a crowded core.
start=$(date +%s)
echo "$CHECKS" | while read -r name cmd; do
    [ -z "$name" ] && continue
    [ $# -gt 0 ] && ! echo " $* " | grep -q " $name " && continue
    echo "$(cat "$C/t.$name" 2>/dev/null || echo 999) $name"
done | sort -rn | cut -d' ' -f2 > $L/.order
N=$(sysctl -n hw.ncpu 2>/dev/null || nproc 2>/dev/null || echo 4)
xargs -P "$N" -n 1 "$PWD/checks.sh" --one < $L/.order
echo "$CHECKS" | awk '{ print $1 }' | grep -xF -f $L/.order > $L/.names   # reported in the list's order

ok=0; bad=0; hit=0
for name in $(cat $L/.names); do
    set -- $(cat "$L/$name.rc")
    last=$(grep -v '^ld: warning' "$L/$name.log" | tail -1 | cut -c1-90)
    if [ "$1" = cached ]; then ok=$((ok + 1)); hit=$((hit + 1)); printf 'ok   %-9s cached %s\n' "$name" "$last"
    elif [ "$1" = 0 ]; then ok=$((ok + 1)); printf 'ok   %-9s %6s %s\n' "$name" "$2" "$last"
    else bad=$((bad + 1)); printf 'FAIL %-9s %6s (exit %s), build/log/%s.log ends:\n' "$name" "$2" "$1" "$name"; tail -8 "$L/$name.log" | sed 's/^/     /'
    fi
done
echo "checks: $ok ok ($hit cached), $bad failed, $(( $(date +%s) - start ))s"
[ $bad = 0 ]
