#!/bin/sh
# The UI rule (UI.md): screens draw through kit.h and nothing else. The compiler
# already refuses it in files that include kit.h; this catches a new file that
# does not. Allowed to touch the layers below: ui.c, kit.c (the library) and
# render.c, render_tex.c, grow.c and sky.c (the world, its creatures and its sky, not UI).
cd "$(dirname "$0")" || exit 1
bad=0
raw='\bui_(fill|text|text_3d|text_w|arrow|item|item_shadow|item_dim|slot|wrap)\('
for f in *.c; do
    case $f in ui.c|kit.c|render.c|render_tex.c|grow.c|sky.c) continue;; esac   # sky.c: the night sky is the world, drawn with render.c
    if grep -nE "$raw" "$f"; then bad=1; fi
    case $f in lightkeep.c) continue;; esac                    # lightkeep.c: the sky's colour is the world's, not UI
    if grep -nE '\bRGB565\(' "$f"; then bad=1; fi
done
if [ $bad = 1 ]; then
    echo "lint-ui: FAIL: UI outside the component library (UI.md): add the part to kit.c / kit.h and use it" >&2
    exit 1
fi
# Plain words (DESIGN.md, Words on screen): the old names stay in the code, never on screen.
# words.c (name ideas) may use any word.
old='^[0-9]+:"[^"a-z]*\b(KEEPS?|MARCH(ES|.S)?|CHARTERS?|CLAIM(S|ED)?|GRANARY|SIEGES?|VAULTS?|YIELDS?|SITES?|SETTLED|PENALTIES|KIT|FEN|SMELT|INGOTS?|GEODE|SHRINE|PILLARS?|BLOOM(ING|S)?|SPAWN|RESPAWN|LEGEND|LOOT|DISARMED|OLD LIGHTS|WORKS|DARTS?|SWARMS?|BRUTES?|WISPS?|WARDENS?|KING|RINGS? [0-9%])\b[^"a-z]*"$'
verb='KEEP (IT|YOUR|THEM|ITEMS|PLAYING|A TORCH)|TO KEEP|KEEPS GOING|BELL RINGS|IT RINGS'
for f in *.c; do
    case $f in words.c) continue;; esac
    if grep -noE '"[^"]*"' "$f" | grep -E "$old" | grep -vE "$verb"; then echo "  ($f: an old word on screen)" >&2; bad=1; fi
done
if [ $bad = 1 ]; then
    echo "lint-ui: FAIL: an old word on screen: use the plain word (DESIGN.md, Words on screen)" >&2
    exit 1
fi
# Shown before told (PLAN.md, learned by playing): a toast that instructs is the answer to something the player
# just did (/* answer */ on its line) or a rule with no body in the world (/* told: why */); else the world shows it.
tell='"[^"]*\b(PRESS|USE|DIG|FIND (THE|A |IT|ONE)|LOOK|PAUSE|TITLE >|PLACE IT|BREAK IT|MAKE ROOM|SLEEP IN|HOE|TRY|FOLLOW|TAKE ONE|SET A|DEFEAT|HIDE|LIGHT A|CLIMB|OPEN THE)\b'
for f in *.c; do
    if grep -nE '\btoast(_now)?\(' "$f" | grep -E "$tell" | grep -vE '/\* *(answer|told:)'; then echo "  ($f: an instruction before a try)" >&2; bad=1; fi
done
if [ $bad = 1 ]; then
    echo "lint-ui: FAIL: a toast tells before the player tried: let the world show it, or mark it /* answer */ or /* told: why */" >&2
    exit 1
fi
(cd .. && sh src/lint-scan.sh) || exit 1
echo "lint-ui: ok (no UI outside kit.c, plain words, shown before told)"
