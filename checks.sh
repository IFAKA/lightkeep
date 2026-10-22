#!/bin/sh
# checks.sh - LIGHTKEEP's checks (make test-lk builds them, then runs this): all at once, one line each.
# usage: ./checks.sh [name...]   (default: all; NOCACHE=1 runs even what the cache already passed)
#
# Each check runs with a clean environment (no knobs leak in: KIT, GLANCE, ...), and the test hosts use a
# simulated date and fixed seeds, so a check's result depends only on its binaries and its command line.
# A pass is cached under the hash of exactly those (lint: of the sources it reads); same hash, same result,
# so it is not run again. A failure is never cached. Full output: build/log/<name>.log
cd "$(dirname "$0")" || exit 1
L=build/log; C=build/cache; T=build/out
mkdir -p $L $C $T

# name, then the command (a shell line)
CHECKS='
lint     games/lightkeep/lint-ui.sh
balance  build/balance | tail -1
ruinsbal build/balance --ruins | tail -1 | grep PASS
vaultsbal build/balance --vaults | tail -1 | grep PASS
seed1    build/headless-lk 3000 1
seed2    build/headless-lk 3000 2 > /dev/null && echo "seed 2 ok"
seed3    build/headless-lk 3000 3 > /dev/null && echo "seed 3 ok"
night4   build/headless-lk-night 6000 4 | head -1
night5   build/headless-lk-night 6000 5 | head -1
shots    build/shots build/out/shots | tail -1
caves    build/caves | tail -2
doors    build/doors
grave    build/grave
title    build/title
places   build/places
names    build/names | tail -1
wonders  build/wonders
diary    build/diary build/out/diary.bin && build/report build/out/diary.bin | head -3
trail    build/trail build/out/trail.bin
alloc    build/alloc | tail -1
night    build/night
craft    build/craft
sound    build/sound
whole    build/whole build/out/whole | tail -1
pets     build/pets
ways     build/ways
food     build/food | tail -1 | grep PASS
dark     build/dark | tail -1 | grep PASS
lands    build/dark --lands | tail -1 | grep PASS
vaults   build/vaults
keeps    build/keeps
ruins    build/ruins
climate  build/climate
body     build/body
wild     build/wild
storm    build/storm
water    build/water
air      build/air
moon     build/moon
bow      build/bow
eclipse  build/eclipse
aurora   build/aurora
plants   build/plants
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

start=$(date +%s)
echo "$CHECKS" | { while read -r name cmd; do
    [ -z "$name" ] && continue
    [ $# -gt 0 ] && ! echo " $* " | grep -q " $name " && continue
    echo "$name"
    (
        k=$(key "$cmd")
        if [ -z "$NOCACHE" ] && [ -f "$C/$k" ]; then
            cp "$C/$k" "$L/$name.log"; echo cached > "$L/$name.rc"
        else
            t0=$(date +%s)                                  # pipefail: a check piped to tail fails as itself
            env -i PATH="$PATH" HOME="$HOME" sh -c "set -o pipefail; $cmd" > "$L/$name.log" 2>&1
            rc=$?
            echo "$rc $(( $(date +%s) - t0 ))s" > "$L/$name.rc"
            [ $rc = 0 ] && cp "$L/$name.log" "$C/$k"
        fi
    ) &
done; wait; } > $L/.names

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
