# UI rule: one component library

Every pixel of menu, screen and overlay UI comes from **`kit.h` / `kit.c`**.
Nothing else in `games/lightkeep` may draw UI, pick a colour, or choose a font size.

## For anyone (anyone) touching a screen

1. Need to show something? Look in `kit.h` first. Compose what is there.
2. Not there? **Add the part to the kit** (a function that takes a rectangle,
   the content and a tone), then use it. Never draw it inline "just this once".
3. Part exists but looks wrong or lacks an option? **Change the part** (new
   argument, new state), so every screen gets it. Do not copy it into a screen.
4. Colours are roles (`K_TEXT`, `K_MUTED`, `K_TITLE`, `K_GOOD`, `K_BAD`,
   `K_INFO`, `K_DIM`, `K_GHOST`, `K_SHOUT`), never RGB. A new role goes in
   `kit.h` and `kit.c`.
5. Do not invent a new layout idiom. Same job, same part: headers
   `kit_title`, footers `kit_footer`, cursor row `kit_row`, cells
   `kit_tile`, scroll `kit_scrollbar` + `kit_more`, centred text `kit_text_c`.
6. **One reading size**: `KIT_BODY` (scale 2, 10 px letters); the kit raises anything smaller. Text longer than
   a line goes through **`kit_flow`** (wrapped to the box, scrolled, bar and arrows when it does not fit; draw it
   twice from one function: once with fb 0 to measure, once to draw). A screen never places a long line at a
   fixed y: it would run off the panel. One line that may be long: `kit_text_clip` (cut with ..).

## Layers

| layer | files | may use |
|---|---|---|
| screens | `menus.c`, `guide.c` (PLACES), `photo.c`, `album.c`, `lightkeep.c` | `kit_*`, `ui_fmt`, `HINT`, clip API |
| the library | `kit.c`, `kit.h` | `ui_*` primitives, RGB |
| the engine | `ui.c` | font, fill, icons, HUD, toasts |
| the world | `render.c` | creatures and sprites (not UI) |

## How it is enforced

* `kit.h` poisons `ui_fill ui_text ui_text_w ui_arrow ui_item* ui_slot ui_wrap`
  (and `RGB565` when a file defines `KIT_SCREEN`): a screen that includes it
  and reaches under the library **does not compile**.
* `games/lightkeep/lint-ui.sh` (run by `make test-lk`) catches a new file that does not
  include `kit.h` at all.
* Test shots (`make test-lk`) check every frame, dirty-rect vs full render.

## Adding a part

Take `fb`, a position or `rect_t`, the content, a `tone_t`. Draw only via the
primitives in `kit.c`. A part that needs a width for layout gets a `fb == 0`
mode that returns it (see `kit_chip`) or a `kit_width`. Keep it a plain
function: no state, no allocation (RAM is budgeted).
