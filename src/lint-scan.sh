#!/bin/sh
# A walk over edits[] (nedits) outside world.c / save.c must say what it sees: `scan: none` (no walk, a count) or `scan: kept` (only kinds edit_keep holds) or `scan: partial`
# (a big region's plain blocks are on the flash only; world.h "THE RULE"). Run from the repo root.
bad=0
for f in src/*.c; do
  case $f in src/world.c|src/save.c) continue;; esac
  n=$(grep -c 'nedits\|edits\[' $f); [ "$n" -eq 0 ] && continue
  m=$(grep -c 'scan: \(kept\|partial\|none\)' $f)
  [ "$m" -eq 0 ] && { echo "lint-scan: $f walks edits[] with no 'scan: kept|partial' mark"; bad=1; }
done
[ $bad -eq 0 ] && echo "lint-scan: ok"
exit $bad
