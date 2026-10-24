# console-core

> **Pico 2 W arrived? Run `pico/bench.sh` in this folder and follow what it says** (plain steps: `pico/FIRST_RUN.md`).

Shared game core + demo game + test host for the console platform. See SPEC.md.

## Run it on your Mac (exact steps)
1. Unzip `console-core.zip`, open Terminal, `cd` into the folder.
2. Install the compiler tools if you don't have them: `xcode-select --install`
3. Install SDL2: `brew install sdl2` (needs Homebrew: https://brew.sh)
4. Test first: `make test` (should print PASS and "seed 2 ok", "seed 3 ok")
5. Window: `make sdl && build/sdl`
   - W A S D (or arrows) move the cursor, K raises a block, J lowers it, Esc quits.
   - On quit it prints the budget report.

## First-person voxel demake (`games/fp/`)
- Play: `make sdl-fp && build/sdl-fp`. W/S walk, A/D turn, hold Space + W/S to look up/down,
  left click (or J) break, right click (or K) place, Q change block. Arrows/Z/X/Enter/Backspace also work.
- Test: `make test-fp`
- Settings: `make sdl-fp FP="-DFP_VIEW_W=240 -DFP_VIEW_H=160 -DFP_SCALE=2"` (view size, pixel size,
  `FP_MAX_DIST` view distance, `SPI_HZ` display link speed).
- Feel the estimated device speed: add `-DSIM_FPS=20` (the window runs at that fps).
- Renderer optimizations (see the header of `games/fp/fp.c`): fixed-point grid traversal,
  per-axis bounds checks on a padded world, sky early-out, precomputed textures/fog, and
  adaptive subsampling (`FP_ADAPT=2`, 0.33% of pixels change by a texel shade).
  Measured in QEMU: 14.8M -> 5.1M instructions per moving frame at full screen.

## Block-world survival game (`games/lightkeep/`, LIGHTKEEP), see HISTORY.md
Play: `make sdl-lk && build/sdl-lk`. Menus: W/S or arrows, Space/Enter = OK, Shift = back.
In the world click the window to capture the mouse. Closing the window saves.

| Action | Keyboard + mouse | Gamepad |
|---|---|---|
| Move / look | W A S D / mouse | left / right stick |
| Jump, swim up | Space | A |
| Sneak (won't fall off edges) | Shift | B |
| Break (hold) / attack | left click | right trigger |
| Use / place / eat / open | right click | left trigger |
| Fish (rod in hand) | right click: cast where you aim; again when the bob goes under: strike; hold: reel | left trigger |
| Hotbar | wheel or Z / C | bumpers or D-pad left/right |
| Inventory + crafting | E or Tab | Back / View |
| Pause (saves) | Esc (also frees the mouse) | Start |
| Fly (creative; developer build only, `make sdl-lk DEV=1`) | double-tap Space | double-tap A |

- Modes: Survival worlds (Creative only in a developer build, `make sdl-lk DEV=1`) (3 save slots, optional 6-letter world code to share a world),
  Today's Race (in the world list: same world for everyone today, race to an iron pickaxe, the time
  comes with a proof code a friend's console can check).
- Built for kids 7-12 (parents buy it): pets (feed a boar apples or a bunny seeds twice, name it,
  it follows or waits), an album of 68 things to find (dark outlines until found), hats it unlocks
  for you and your pets (wardrobe), painted blocks mixed from flowers, glass, lamps, bricks.
  A camera (pause -> Camera: one free camera that starts in your eyes, looking where you look; fly with the
  left stick / WASD, A up, B down, turn with the right stick or mouse, X / Y zoom up to 3x; a step away shows you and your pets) and a
  photo wall (pause -> Photos): photos are redrawn from a
  ~240-byte recipe and keep showing the world as it was, even after you change it.
  Gentle nights by default. Parents: a daily play-time limit behind a PIN (Settings -> Parents).
- Loop: wood -> crafting table -> wood/stone/iron tools -> torches, furnace, farming, boars for food,
  the land's hungry hunters at night, Sky Gems deep down -> craft and light the Beacon (ending).
- 16 goals guide new players (pause -> Goals shows how to do the next one). Saves at dawn, on pause and on close
  (`./saves/`). Crops planted keep growing on real days you are away.
- Test: `make test-lk` (menus and nights included, plus the scripted session below). CPU estimate: `make cpu-lk`.
  Screenshots of a scripted session (every screen; each frame also checked like the selftest): `make shots && build/shots`.
  Map pictures to share, from a saved world (reads `./saves`, never writes): `make isomap && build/isomap -n 64 -p 12 map.png`
  (up to 160 blocks across; `-photo K` draws the album's map photo K big; `build/isomap -h` for the rest).

### Dev mode: a night or a camp, fast (developer only)
`./dev.sh play --night 3 --food rich` opens the window game in real survival, no title, at night 3 beside a rich camp (8 crops;
`--food lean` has 2, `--moon new|full`, `--seed N`, `--at dx,y,dz`, `--heal`). F3 shows a readout of real numbers: night, moon,
the cell's food, hunger and boldness, hunters near, last bite or loss. `./dev.sh run --seed 3 --night 3 --food rich --frames 3000 --report`
runs headless and prints one line (`--shot PATH.ppm` also saves the last frame); the log is build/log/dev.log. Shipping builds
`./dev.sh play --pico --night 3 --food rich` (or `LK_DEV_NIGHT=3 LK_DEV_START=1 make pico-play-dev`) is the same on the Pico 2 model window. Shipping builds
contain none of it (`strings build/sdl-lk | grep -c LK_DEV` is 0).

## CPU estimate without a board (`make cpu-fp`)
Needs `brew install qemu arm-none-eabi-gcc`. Builds the game for the Pico 2's CPU core (Cortex-M33),
runs it in QEMU, counts instructions per frame (exact) and converts to ms with an ASSUMED
1.2-1.8 cycles per instruction. Takes the same `FP="..."` settings. Rough (+-30-50 %); only a board is exact.
Overclock estimate: `-DCPU_MHZ=300` (widely reported stable at stock voltage, but not guaranteed).

## Play at the Pico 2's speed (`make pico-play`)
Needs `brew install qemu sdl2` and the Arm GNU toolchain (the Makefile finds `~/.local/armgnu/*/bin`, or pass `ARMCC=`).
Runs the real Pico 2 binary under QEMU in a window, paced as the Pico would show it (about 3 fps at the measured
4.4 cycles per instruction); status in the title. Keys as `make sdl-lk`. Options and the model: PICO.md.
`make pico-play PHOTOS=1` gives the first save slot real room for its photos (and 16 small pictures), so the album can be tried; the plain build's 1 KB blobs hold no picture.

## Status
- `make test` (headless): built and run, passes.
- `make sdl` / `make sdl-fp` (window): built and run on macOS with SDL2 2.32.
- `make cpu-fp` (QEMU): built and run; its ray-march step count matches the Mac build exactly.
- `make test-lk` / `make cpu-lk`: built and run, pass (0 mismatches on 17 seeds, up to 8000 frames each,
  and on the 401-frame scripted session).
- `make sdl-lk`: built and started (title screen). Screens checked through `make shots`; not played by hand by me.

## Layout
  HISTORY.md (why, by milestone). Every binary goes to `build/`; `make test-lk` runs the checks in parallel and caches passes.
- `include/` the contract (platform.h, game.h, services.h: clock and save storage)
- `core/` drawing helpers, budget meter, frame runner (portable C, same code goes on the Pico)
- `games/iso/` demo game, `games/fp/` first-person demake, `games/lightkeep/` block-world survival game
- `hal/` hosts: headless test, SDL window (with sound and save files), QEMU estimate, LIGHTKEEP screenshots.
  The Pico host is in `pico/` (see PICO.md: parts, wiring, build, benchmark); it compiles but has not run on a board.
