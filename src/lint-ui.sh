#!/bin/sh
# The UI rule (UI.md): screens draw through kit.h and nothing else. The compiler
# already refuses it in files that include kit.h; this catches a new file that
# does not. Allowed to touch the layers below: ui.c, kit.c (the library) and
# render.c and sky.c (the world, its creatures and its sky, not UI).
cd "$(dirname "$0")" || exit 1
bad=0
raw='\bui_(fill|text|text_3d|text_w|arrow|item|item_shadow|item_dim|slot|wrap)\('
for f in *.c; do
    case $f in ui.c|kit.c|render.c|sky.c) continue;; esac   # sky.c: the night sky is the world, drawn with render.c
    if grep -nE "$raw" "$f"; then bad=1; fi
    case $f in lightkeep.c) continue;; esac                    # lightkeep.c: the sky's colour is the world's, not UI
    if grep -nE '\bRGB565\(' "$f"; then bad=1; fi
done
if [ $bad = 1 ]; then
    echo "lint-ui: FAIL: UI outside the component library (games/lightkeep/UI.md): add the part to kit.c / kit.h and use it" >&2
    exit 1
fi
echo "lint-ui: ok (no UI outside kit.c)"
