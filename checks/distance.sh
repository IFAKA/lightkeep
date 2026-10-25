#!/bin/sh
# distance.sh OUT.json - cost against view distance, from the real engine (checks/hal_distance.c on the host; the Pico model's instructions when
# qemu and the Arm toolchain exist and PICO=1). Each setting is a real compile flag of the game (LK_MAX_DIST with the WIN it needs, LK_FAR,
# FAR_FOG, the governor's fixed level LK_GOV_FIX); one build per setting (make hostvar), one fixed camera each (meadow, vista).
# usage: checks/distance.sh OUT.json [--pico]
cd "$(dirname "$0")/.." || exit 1
OUT=${1:-build/distance.json}; PICO=; [ "$2" = "--pico" ] && PICO=1
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
GOV='-DLK_GOV=1 -DLK_MHZ=250'
# id|label|group|flags
cat > "$T/list" <<LIST
far_on_d20|far view on, real blocks to 20, fog whole at 56 (the shipped setting)|far|
far_off_d20|far view off, world ends at 20|far|-DLK_FAR=0
far_on_d12|far view on, real blocks to 12|dist|-DLK_MAX_DIST=12
far_on_d16|far view on, real blocks to 16|dist|-DLK_MAX_DIST=16
far_off_d8|far view off, real blocks to 8|dist|-DLK_FAR=0 -DLK_MAX_DIST=8
far_off_d12|far view off, real blocks to 12|dist|-DLK_FAR=0 -DLK_MAX_DIST=12
far_off_d16|far view off, real blocks to 16|dist|-DLK_FAR=0 -DLK_MAX_DIST=16
far_on_fog40|far view on, fog whole at 40|fog|-DFAR_FOG=40
far_on_fog48|far view on, fog whole at 48|fog|-DFAR_FOG=48
gov_l1|governor level 1 (no ambient occlusion)|gov|$GOV -DLK_GOV_FIX=1
gov_l3|governor level 3 (no look blend, no cloud shadows)|gov|$GOV -DLK_GOV_FIX=3
gov_l4|governor level 4 (far water opaque)|gov|$GOV -DLK_GOV_FIX=4
gov_l5|governor level 5 (flat 4x4 at any distance)|gov|$GOV -DLK_GOV_FIX=5
gov_l8|governor level 8 (a shadow edge does not split a cell)|gov|$GOV -DLK_GOV_FIX=8
gov_l11|governor level 11 (flat where four depths are within 1/2)|gov|$GOV -DLK_GOV_FIX=11
gov_l13|governor level 13 (coarsest)|gov|$GOV -DLK_GOV_FIX=13
gov_l0|governor level 0 (finest, governor compiled in)|gov|$GOV -DLK_GOV_FIX=0
LIST
: > "$T/rows"
while IFS='|' read -r id label group flags; do
  make -s hostvar SRC=checks/hal_distance.c OUT="$T/b_$id" DVF="$flags" >"$T/mk.log" 2>&1 || { echo "distance: build of $id failed" >&2; tail -5 "$T/mk.log" >&2; continue; }
  m=$("$T/b_$id" meadow); v=$("$T/b_$id" vista)
  pico=null
  if [ -n "$PICO" ]; then
    line=$(./prof.sh --flags "$flags" still 2>&1 | grep '^still draw ' | head -1)
    pico=$(echo "$line" | sed -n 's|^still draw \([0-9.]*\)/\([0-9.]*\)/\([0-9.]*\)/\([0-9.]*\) M insns, \([0-9]*\) frames.*|{"min":\1,"median":\2,"p95":\3,"max":\4,"frames":\5}|p')
    [ -n "$pico" ] || pico=null
  fi
  printf '{"id": "%s", "label": "%s", "group": "%s", "flags": "%s", "meadow": %s, "vista": %s, "pico_still_draw_minsns": %s}\n' "$id" "$label" "$group" "$flags" "$m" "$v" "$pico" >> "$T/rows"
  echo "distance: $id done" >&2
done < "$T/list"
python3 -I - "$T/rows" "$OUT" <<'PY'
import json, sys
rows = [json.loads(l) for l in open(sys.argv[1])]
# the draw runs from SRAM at CPI 1.5 (PICO.md), so one M insns is 6 ms at 250 MHz; the site shows ms
for r in rows:
    m = r.get("pico_still_draw_minsns")
    r["pico_still_draw_ms"] = {k: round(m[k] * 1.5 * 4, 1) for k in ("min", "median", "p95", "max")} if m else None
json.dump({"settings": rows}, open(sys.argv[2], "w"), separators=(",", ":"))
PY
