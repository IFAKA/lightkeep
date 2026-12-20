#!/usr/bin/env python3
"""web/font.py SRC OUT: copy the game's 3x5 font (the glyphs table in src/ui.c) and its UI colours (src/kit.c)
into a JS file for the web page, so the page's letters and colours are the game's own and never drift from them."""
import json, re, sys
src, out = sys.argv[1], sys.argv[2]
ui = open(src + '/ui.c').read()
table = ui[ui.index('glyphs[] = {'):]
table = table[:table.index('};')]
glyphs = re.findall(r'"([.#|]+)"', table)
assert len(glyphs) == 64, len(glyphs)            # ' ' to '_'
kit = open(src + '/kit.c').read()
cols = {m[0]: '#%02x%02x%02x' % tuple(map(int, m[1:]))
        for m in re.findall(r'#define (C_\w+)\s+RGB565\((\d+),\s*(\d+),\s*(\d+)\)', kit)}
open(out, 'w').write('/* made by web/font.py from src/ui.c and src/kit.c: do not edit */\n'
                     'var LK_GLYPHS = %s;\nvar LK_COL = %s;\n' % (json.dumps(glyphs), json.dumps(cols)))
