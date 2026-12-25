# LIGHTKEEP

A block-world survival game for a Raspberry Pi Pico 2 (320x240, 400 KB RAM), simulated on the Mac.
The game as it is now: DESIGN.md.

This repo holds the game (`src/`), its checks (`checks/hal_*.c`, one driver each).
The platform (`include/`, `core/`, the hosts in `hal/`, `pico/`, `console.mk`) is the **console-core** repo (https://github.com/IFAKA/console-core).
It must sit next to this repo, at `../console-core` (lanes find it from their own folders), or pass `CONSOLE=<path>` to make.

**Play it in your browser:** https://lightkeep-teardown.vercel.app/play (no install; your world saves in the browser; publish a new build: `web/deploy.sh`)

Trailer (45 s, every picture and game sound from the game itself; rebuild: `python3 checks/trailer.py OUT.mp4 --samples DIR`, samples: see `checks/trailer_score.py`): [docs/trailer.mp4](docs/trailer.mp4)

<img src="docs/pics/title.png" width="320"> <img src="docs/pics/day.png" width="320">
<img src="docs/pics/night.png" width="320"> <img src="docs/pics/view.png" width="320">

You see land up to 224 blocks away in every direction (14 chunks of 16 blocks), by day in the open. The first 20 blocks are drawn
in full; past that, from two coarse height maps of 1,568 bytes together ([how](https://lightkeep-teardown.vercel.app/how#c6)).

On a real Pico 2, over one night: the slowest 1 frame in 100 took 32.9 ms (30 fps is 33.3 ms), with detail turned down to the lowest level ([how](docs/SPEED.md)). MIT license.

## Run it on your Mac
1. `xcode-select --install` (compiler), `brew install sdl2` (window).
2. `make sdl-lk && build/sdl-lk`. Menus: W/S or arrows, Space/Enter = OK, Shift = back.
   In the world click the window to capture the mouse. Closing the window saves (`./saves/`).
   If the window opens but takes no keys or clicks (a program started from a terminal or tmux can get such a window),
   start it as a real macOS app instead: `make sdl-lk && ./play-mac.sh`.
   On a real Pico 2 on USB with no screen: flash the `-DLINK=ON` build once (console-core PICO.md, "Play over USB"), then `./play-mac.sh --pico`.
3. Test: `make test-lk` (all checks in parallel, passes cached). Screens of a scripted session: `make shots && build/shots /tmp/s`.

In the game: wood, a crafting table, then wood, stone and iron tools. Torches, a furnace, farming, pets, fishing, a raft,
gems deep down. Hungry animals come at night for what you grow and store. There is no final boss and no ending.
Settings: monsters NORMAL (default), GENTLE or OFF. Parents: a daily play-time limit behind a PIN.
Map pictures from a saved world: `make isomap && build/isomap -n 64 -p 12 map.png` (`-h` for the rest).

## Dev mode: a night or a camp, fast (developer only)
`./dev.sh play --night 3 --food rich` opens the window game in real survival at night 3 beside a rich camp
(`--food lean`, `--moon new|full`, `--seed N`, `--at dx,y,dz`, `--heal`). F3 shows a readout of real numbers.
`./dev.sh run --seed 3 --night 3 --food rich --frames 3000 --report` runs headless and prints one line
(`--shot PATH.ppm` saves the last frame); log: build/log/dev.log. `--pico` plays it on the Pico 2 model.
Shipping builds contain none of it.

## Play at the Pico 2's speed
Needs `brew install qemu sdl2` and the Arm GNU toolchain (found in `~/.local/armgnu/*/bin`, or pass `ARMCC=`).
`make pico-play` runs the real Pico 2 binary under QEMU in a window, paced as the Pico would show it (about 3 fps).
Options and the model: PICO.md in console-core.
The board: `pico/` in console-core (`pico/bench.sh`, `pico/FIRST_RUN.md`).

## Layout
- `src/` the game, `checks/` one driver per check (`checks.list` says how each runs), `web/` the browser page.
- How it runs at 30 fps on a Pico 2 (a guide for other projects): docs/SPEED.md.

## Support

If this project helps you, you can support it on Ko-fi: https://ko-fi.com/zfaka

A Pico copy that starts like home: open `web/pico-install.html`, choose `lightkeep.uf2`, copy the file it makes.
