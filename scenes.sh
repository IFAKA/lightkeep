#!/bin/sh
# scenes.sh - the console's scenes.sh, run for this game (see console-core/scenes.sh for what it does and its options).
D=$(cd "$(dirname "$0")" && pwd)
export CONSOLE=$(cd "$D" && make -s print-console) || exit 1
GAME=$D PROF_SRC=src exec "$CONSOLE/scenes.sh" "$@"
