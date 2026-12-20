#!/bin/sh
# playtest.sh - PLAN 19.5 step 11 (3 new people, 15 min, no help): capture a player, then read the table. See PLAYTEST.md.
#   ./playtest.sh play NAME            Mac: a fresh game folder playtest/NAME, the game window (make sdl-lk). One command per player.
#   ./playtest.sh board NAME [--port P]  Board: reads the trail back over USB serial ("blob 8", 115200 baud, /dev/cu.usbmodem*) into
#                                      playtest/NAME.hex; prints the visit number to pass to --since for the next player.
#                                      Needs the board running the USB build and sitting at play or pause. Do not run it by accident.
#                                      (picotool cannot read it: the saves are a wear-levelled store in the last 3 MB of flash, not a file;
#                                      a raw copy for a backup only is: picotool save -r 0x10100000 0x10400000 saves.bin, for a 4 MB board)
#   ./playtest.sh report [--since N] [PATH...]   one table row per player. PATH: a game folder (playtest/NAME), a blob8.bin,
#                                      or a board dump (playtest/NAME.hex). Default: saves. --since N: only visits numbered N or more.
#   ./playtest.sh bots [N] [--mode survival|race] [--frames F]   N naive bots (default 50) play F frames (default 27,000 = 15 min) on N lands of each start
#                                      kind (START, TODAY'S RACE), one process per core, no drawing; one line out, a row per seed and every 120 s stuck state in build/log/bots.log
#   ./playtest.sh check                the check: a bot plays a land and its first night, the report reads its trail (checks.list: playtest)
cd "$(dirname "$0")" || exit 1
mode=$1; [ $# -gt 0 ] && shift
case $mode in
play)
    [ $# -ge 1 ] || { sed -n 2,13p "$0" | sed 's/^# \{0,1\}//' >&2; exit 2; }
    [ -e "playtest/$1" ] && { echo "playtest.sh: playtest/$1 exists: one folder per player, pick a new name" >&2; exit 1; }
    mkdir -p "playtest/$1" && make -s sdl-lk >/dev/null || exit 1
    echo "playtest.sh: $1 plays; the trail is saved in playtest/$1 (when done: ./playtest.sh report playtest/$1)"
    LK_SAVES="$PWD/playtest/$1" exec build/sdl-lk;;
board) [ $# -ge 1 ] || { sed -n 2,13p "$0" | sed 's/^# \{0,1\}//' >&2; exit 2; }
    exec python3 -I checks/playtest_report.py board "$@";;
report) exec python3 -I checks/playtest_report.py "$@";;
check)
    make -s build/first >/dev/null || exit 1
    t=build/log/playtest.trail; mkdir -p build/log
    build/first --seed "${SEED:-10}" --trail $t >/dev/null || exit 1
    python3 -I checks/playtest_report.py $t | tee build/log/playtest.log | sed -n 1,2p   # the bot's land (seed 10) finishes the five firsts
    awk 'NR==2 && $NF=="PASS" && $2!="-" && $3!="-" && $4!="-" && $5!="-" && $6!="-" && $7=="yes"' build/log/playtest.log | grep -q .;;
bots)
    n=50; [ "${1:-}" ] && case $1 in -*) ;; *) n=$1; shift;; esac
    make -s build/first >/dev/null || exit 1
    mkdir -p build/log
    nice build/first --bots "$n" "$@" --log build/log/bots.log | tr '\n' ' '; echo "(rows: build/log/bots.log)";;
*) sed -n 2,13p "$0" | sed 's/^# \{0,1\}//' >&2; exit 2;;
esac
