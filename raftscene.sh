#!/bin/sh
# raftscene.sh [FRAMES] - the raft's streaming cost on the Pico 2 model: a turning ride (stick forward, turn right) at RAFT_K 1.5 .. 3 times the walk,
# against the plain walk, over any ground (-DLK_AUTO_RAFT: raft.c glides 4 blocks over the land, since a lake is not 500 blocks long). One line a speed:
# frames over 33.3 ms, the worst, the p99. Needs qemu and the Arm toolchain (like scenes.sh). Elfs and csv in build/scenes/.
cd "$(dirname "$0")" || exit 1
F=${1:-900}
INIT="-DLK_AUTO_INIT='raft.on=RAFT_RIDING;P.y+=3;raft.x=P.x;raft.z=P.z;raft.y=P.y'"
KEYS='0-999:LY=127,0-999:RX=100'
D=build/scenes; mkdir -p $D
make -s build/pico-play >/dev/null && make -s build/picoplay-auto.elf >/dev/null 2>&1 || { echo "raftscene.sh: build failed"; exit 1; }
one() {   # name, extra flags
  e=$D/rs-$1.elf
  make -s armvar OUT=$e ARMX="$2" > $D/rs-$1.log 2>&1 || { echo "$1: build failed ($D/rs-$1.log)"; return; }
  build/pico-play --headless --frames "$F" --keys "$KEYS" --elf $e --log /dev/null --csv $D/rs-$1.csv --skip 60 > $D/rs-$1.out 2>&1
  awk 'NR>60 {print $7}' $D/rs-$1.csv | sort -n | awk -v n=$1 '{v[NR]=$1; if ($1>33.4) o++; m=$1} END {printf "%-10s %3d/%d (%.1f%%) max %.1f ms p99 %.1f ms\n", n, o, NR, 100*o/NR, m, v[int(NR*0.99)]}'
}
for k in 1.5 2.0 2.25 2.5 3.0; do one k$k "-DLK_AUTO_RAFT -DRAFT_K=${k}f $INIT" & done
one walk "" &
wait
