#!/bin/bash
# board-run.sh N [DIR]: one board run. Backs up the whole flash to ~/pico-backup, loads the measuring image from DIR
# (default build/pico-measure), takes 240 s of numbers (board-measure.sh), loads the game image back. Log: docs/board/board-runN.log.
# Rewrites the board's flash: only with the player's yes.
set -e -o pipefail
N=${1:?run number}; I=${2:-build/pico-measure}; P=/opt/homebrew/bin/picotool; D=$(date +%Y-%m-%d-%H%M); LOG=docs/board/board-run$N.log
cd "$(dirname "$0")"
port() { for i in $(seq 1 60); do if ls /dev/cu.usbmodem* >/dev/null 2>&1 || ! $P info 2>&1 | grep -q "No accessible"; then return 0; fi; sleep 1; done; echo "board not back after 60 s"; return 1; }
for f in lightkeep_measure.uf2 lightkeep.uf2; do test -f "$I/$f" || { echo "missing $I/$f"; exit 1; }; done
port
# A run cut while the game had an erase paused leaves the chip ignoring erases (flash bits only AND, every load
# fails verify; 2026-12-20). tools/flashfix runs from RAM: erase resume, chip reset, back to the loader.
FF=build/flashfix; if [ ! -f $FF/flashfix.uf2 ]; then cmake -S tools/flashfix -B $FF -DPICO_BOARD=pico2 >/dev/null && cmake --build $FF -j8 >/dev/null; fi
fix() { $P load -x $FF/flashfix.uf2 -f >/dev/null; sleep 3; port; }
fix
mkdir -p ~/pico-backup docs/board
$P save -r 0x10000000 0x10400000 ~/pico-backup/pico2w-before-run$N-$D.bin -f
sleep 2; port; fix
$P load -v -x "$I/lightkeep_measure.uf2" -f
./board-measure.sh 240 | tee "$LOG"
sleep 2; port; fix
$P load -v -x "$I/lightkeep.uf2" -f
echo "BOARD RUN $N DONE: log $LOG"
