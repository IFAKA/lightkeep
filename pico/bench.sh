#!/bin/sh
# The first real-board test for this game: console-core's pico/bench.sh, run for this repo (see it for the options).
D=$(cd "$(dirname "$0")/.." && pwd)
CONSOLE=$(cd "$D" && make -s print-console) || exit 1
GAME=$D exec "$CONSOLE/pico/bench.sh" "$@"
