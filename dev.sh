#!/bin/sh
# dev.sh - debug the loop (a night, a camp) fast, in real survival: the game with LK_DEV (games/lightkeep/dev.h). Developer only: the shipping
# build has none of it.
#   ./dev.sh play [FLAGS]                  the window game at once (no title), unsaved, the readout on (F3 toggles it)
#   ./dev.sh run  [FLAGS] --frames N [--shot PATH.ppm] [--report] [--nocache]
#                                           headless, N frames of build/loop's player (an hour at the house, the store, the far end),
#                                           ONE line: seed 3 night 3 rich: hunters met 2, crops eaten 40%, bites 0, hunter-hours 2.4
# FLAGS: --seed N  --night N  --moon new|full  --food rich|lean  --at dx,y,dz  (play only: --heal  --no-panel  --pico: the Pico 2 model window, make pico-play-dev)
# run writes the full output to build/log/dev.log; --shot also writes PATH as a PNG beside the PPM (sips) and ends the line with its path.
# A run is deterministic, so its line is cached under the hash of build/dev and the flags (a run with --shot is cached while PATH exists).
# Example: ./dev.sh play --pico --night 3 --food rich (the Pico 2 model window)   ./dev.sh play --night 3 --food rich      ./dev.sh run --seed 3 --night 3 --food lean --frames 3000 --report
cd "$(dirname "$0")" || exit 1
mode=$1; [ $# -gt 0 ] && shift
L=build/log; C=build/cache; mkdir -p $L $C
usage() { sed -n 2,13p "$0" | sed 's/^# \{0,1\}//' >&2; exit 2; }
seed=; night=; moon=; food=; at=; heal=; pico=; panel=1; frames=3000; shot=; report=; nocache=
while [ $# -gt 0 ]; do
    case $1 in
        --seed) seed=$2; shift;; --night) night=$2; shift;; --moon) moon=$2; shift;; --food) food=$2; shift;; --at) at=$2; shift;;
        --frames) frames=$2; shift;; --shot) shot=$2; shift;; --heal) heal=1;; --no-panel) panel=;; --pico) pico=1;; --report) report=1;; --nocache) nocache=1;;
        *) echo "dev.sh: unknown flag $1" >&2; usage;;
    esac
    shift
done
case $mode in
play)
    bin=build/sdl-lk-dev; [ -n "$pico" ] && bin=build/picoplay-dev.elf
    make -s $bin${pico:+ build/pico-play} > $L/dev.log 2>&1 || { echo "dev.sh: build failed, see $L/dev.log"; exit 1; }
    export LK_DEV_START=1
    [ -n "$seed" ] && export LK_DEV_SEED=$seed
    [ -n "$night" ] && export LK_DEV_NIGHT=$night
    [ -n "$moon" ] && export LK_DEV_MOON=$moon
    [ -n "$food" ] && export LK_DEV_FOOD=$food
    [ -n "$at" ] && export LK_DEV_AT=$at
    [ -n "$heal" ] && export LK_DEV_HEAL=1
    [ -n "$panel" ] && export LK_DEV_PANEL=1
    echo "dev.sh play: seed ${seed:-random} night ${night:-1} ${moon:+$moon moon }${food:+$food food}${at:+ at $at} (F3: readout)"
    [ -n "$pico" ] && exec build/pico-play --elf build/picoplay-dev.elf
    exec build/sdl-lk-dev;;
run)
    make -s build/dev > $L/dev.log 2>&1 || { echo "dev.sh: build failed, see $L/dev.log"; exit 1; }
    args="--seed ${seed:-1} --frames $frames${night:+ --night $night}${moon:+ --moon $moon}${food:+ --food $food}${at:+ --at $at}${report:+ --report}${shot:+ --panel}"
    key=$({ echo "$args"; shasum build/dev; } | shasum | cut -c1-16)
    if [ -z "$nocache" ] && [ -f "$C/dev.$key" ] && { [ -z "$shot" ] || [ -f "$shot" ]; }; then
        line=$(cat "$C/dev.$key"); echo "$line"; exit 0
    fi
    [ -n "$shot" ] && args="$args --shot ${shot%.png}"
    build/dev $args > $L/dev.log 2>&1 || { echo "dev.sh: build/dev failed, see $L/dev.log"; exit 1; }
    line=$(tail -1 $L/dev.log)
    if [ -n "$shot" ]; then
        png=${shot%.ppm}; png=${png%.png}.png
        sips -s format png "${shot%.png}" --out "$png" > /dev/null 2>&1 && line="$line -> $png"
    fi
    echo "$line" > "$C/dev.$key"
    echo "$line";;
*) usage;;
esac
