CC      ?= cc
CFLAGS  ?= -O2 -std=c11 -Wall -Wextra
INC     := -Iinclude -Icore -Ihal
CORE    := core/gfx.c core/budget.c core/runner.c
ISO     := games/iso/iso.c
FPG     := games/fp/fp.c
MCG     := $(wildcard games/mc/*.c)

# First-person knobs, e.g.  make sdl-fp FP="-DFP_VIEW_W=240 -DFP_VIEW_H=160"
# Faster display link:      make sdl-fp FP="-DSPI_HZ=62500000u"
FP      ?=
# Block-world game knobs, e.g.  make sdl-mc MC="-DMC_VIEW_W=240 -DMC_VIEW_H=160"
MC      ?=
# mc draws in strips: no framebuffer (the LCD keeps the picture), see GAME_STRIPS in include/game.h
MCD     := -DGAME_STRIPS
# the window's (and the web page's) title: the game's name, as GAME_TITLE in games/mc/mc.h
MCW     := -DWINDOW_TITLE='"LIGHTKEEP"'
# test builds: every save is read back and compared with the edit table
MCT     := -DSAVE_VERIFY

all: headless

# Run after linking every game build: over the RAM budget, the binary is deleted and make fails.
RAM_CHECK = ./$@ --ram-check || { rm -f $@; exit 1; }

headless: $(CORE) $(ISO) hal/hal_headless.c
	$(CC) $(CFLAGS) $(INC) $^ -o $@
	$(RAM_CHECK)

# Mac window: brew install sdl2
sdl: $(CORE) $(ISO) hal/hal_sdl.c
	$(CC) $(CFLAGS) $(INC) $^ -o $@ $$(sdl2-config --cflags --libs)
	$(RAM_CHECK)

headless-fp: $(CORE) $(FPG) hal/hal_headless.c
	$(CC) $(CFLAGS) $(FP) $(INC) $^ -o $@
	$(RAM_CHECK)

sdl-fp: $(CORE) $(FPG) hal/hal_sdl.c
	$(CC) $(CFLAGS) $(FP) $(INC) $^ -o $@ $$(sdl2-config --cflags --libs)
	$(RAM_CHECK)

# The test build also taps START / SELECT now and then, so menus are exercised.
headless-mc: $(CORE) $(MCG) hal/hal_headless.c
	$(CC) $(CFLAGS) -DTEST_MENU_BUTTONS $(MCD) $(MCT) $(MC) $(INC) $^ -o $@
	$(RAM_CHECK)

# Same, with 40-second days starting at dusk: nights, monsters and torches get tested.
headless-mc-night: $(CORE) $(MCG) hal/hal_headless.c
	$(CC) $(CFLAGS) -DTEST_MENU_BUTTONS -DMC_DAY_LEN=1200 -DMC_START_TOD=650 $(MCD) $(MCT) $(MC) $(INC) $^ -o $@
	$(RAM_CHECK)

# Keyboard + mouse mapped onto the two sticks (SDL_STICKS), plus any gamepad.
sdl-mc: $(CORE) $(MCG) hal/hal_sdl.c
	$(CC) $(CFLAGS) -DSDL_STICKS $(MCD) $(MCW) $(MC) $(INC) $^ -o $@ $$(sdl2-config --cflags --libs)
	$(RAM_CHECK)

# Browser build (brew install emscripten): make web-mc, then serve build-web/ (see WEB.md).
# gnu11 because EM_ASM needs it; saves persist in IndexedDB.
web-mc: $(CORE) $(MCG) hal/hal_sdl.c
	mkdir -p build-web
	emcc -O2 -std=gnu11 -DSDL_STICKS $(MCD) $(MCW) $(MC) $(INC) $^ -o build-web/index.html -sUSE_SDL=2 \
	  -sALLOW_MEMORY_GROWTH -sEXPORTED_RUNTIME_METHODS=FS -sEXPORTED_FUNCTIONS=_main,_mc_fs_ready -lidbfs.js

# Screenshots of a scripted mc session (developer tool): ./shots [dir] writes PPM files.
shots: $(CORE) $(MCG) hal/hal_shots.c
	$(CC) $(CFLAGS) $(MCD) $(MCT) $(MC) $(INC) $^ -o $@

# The photo album's grid (developer test): ./grid exits 1 on a failure.
grid: $(CORE) $(MCG) hal/hal_grid.c
	$(CC) $(CFLAGS) $(MCD) $(MCT) $(MC) $(INC) $^ -o $@

# Door rules checked through the real input path (developer test): ./doors exits 1 on a failure.
doors: $(CORE) $(MCG) hal/hal_doors.c
	$(CC) $(CFLAGS) $(MCD) $(MCT) $(MC) $(INC) $^ -o $@

# Grave rules checked through the real input path (developer test): ./grave exits 1 on a failure.
grave: $(CORE) $(MCG) hal/hal_grave.c
	$(CC) $(CFLAGS) $(MCD) $(MCT) $(MC) $(INC) $^ -o $@

# The picture behind the title menus (developer test): ./title [dir] exits 1 on a failure, dir: PPM shots.
title: $(CORE) $(MCG) hal/hal_title.c
	$(CC) $(CFLAGS) $(MCD) $(MCT) $(MC) $(INC) $^ -o $@

# Getting home (places, the arrow, the way back, beds) through the real input path: ./places [dir] exits 1 on a failure.
places: $(CORE) $(MCG) hal/hal_places.c
	$(CC) $(CFLAGS) $(MCD) $(MCT) $(MC) $(INC) $^ -o $@

# Names (ideas, the letter entry completing words, a keyboard typing) through the real input path: ./names [dir] exits 1 on a failure.
names: $(CORE) $(MCG) hal/hal_names.c
	$(CC) $(CFLAGS) $(MCD) $(MCT) $(MC) $(INC) $^ -o $@

# The wonders and their lights through the real input path: ./wonders [dir] exits 1 on a failure, dir: PPM shots.
wonders: $(CORE) $(MCG) hal/hal_wonders.c
	$(CC) $(CFLAGS) $(MCD) $(MCT) $(MC) $(INC) $^ -o $@ -lm

# The play diary through the real input path: ./diary [out.bin] exits 1 on a failure; out.bin: its blob, for ./report.
diary: $(CORE) $(MCG) hal/hal_diary.c
	$(CC) $(CFLAGS) $(MCD) $(MCT) $(MC) $(INC) $^ -o $@ -lm

# What the play diary says (saves/blob16.bin, or a file; --hex: the Pico's "blob 16" over USB): ./report [-h]
report: hal/hal_report.c
	$(CC) $(CFLAGS) $(INC) $^ -o $@

# The player's plan and the allocator (the driver each visit leads with): a walk-forward model against bands, then
# visits through the real input path: ./alloc exits 1 on a failure.
alloc: $(CORE) $(MCG) hal/hal_alloc.c
	$(CC) $(CFLAGS) $(MCD) $(MCT) $(MC) $(INC) $^ -o $@ -lm

# The night sky (the moon, stars, a falling star and its crater), travel by light, the music's scales and the
# welcome's LAST TIME line, through the real input path: ./night [dir] exits 1 on a failure, dir: PPM shots.
night: $(CORE) $(MCG) hal/hal_night.c
	$(CC) $(CFLAGS) $(MCD) $(MCT) $(MC) $(INC) $^ -o $@ -lm

# The craft pass (milestone 6): the textures' shading and value, the sky, the night, the hand, the logo, motion, sound,
# ambience and the colour roles under simulated colour-blindness, against LIGHTKEEP.md's bands: ./craft [dir] exits 1 on a failure.
craft: $(CORE) $(MCG) hal/hal_craft.c
	$(CC) $(CFLAGS) $(MCD) $(MCT) $(MC) $(INC) $^ -o $@ -lm

# One game (milestone 8): one mood for the picture and the sound, each act answered by sound and motion, the creatures
# at the world's texel size, the water, the presses for common tasks and the motion of every screen change: ./whole [dir].
whole: $(CORE) $(MCG) hal/hal_whole.c
	$(CC) $(CFLAGS) $(MCD) $(MCT) $(MC) $(INC) $^ -o $@ -lm

# The soundtrack (milestone 7): every sound's loudness by category, the key, DC, low end and aliasing, the composer's
# melodies over 300 pieces, the duck, distance, the cave's echo and the limiter: ./sound [dir] exits 1 on a failure, dir: WAVs.
sound: $(CORE) $(MCG) hal/hal_sound.c
	$(CC) $(CFLAGS) $(MCD) $(MCT) $(MC) $(INC) $^ -o $@ -lm

# The soundtrack as an album to listen to (ALBUM.md): the game's composer, arranged into 12 tracks and rendered
# at 44.1 kHz stereo with its loudness, peak and key bands: ./album [dir] (default soundtrack/), exits 1 on a failure.
album: $(CORE) $(MCG) hal/hal_album.c
	$(CC) $(CFLAGS) $(MCD) $(MC) $(INC) $^ -o $@ -lm

# The album's cover, a scene staged in a world and drawn by the game's own renderer (ALBUM.md): ./cover out.ppm
cover: $(CORE) $(MCG) hal/hal_cover.c
	$(CC) $(CFLAGS) -DMC_EDIT_CAP=65000 -DWIN=176 -DMC_MAX_DIST=64 $(MCD) $(MC) $(INC) $^ -o $@ -lm

# The backtest of the wonders: hundreds of seeds through the world generation, against target bands: ./balance [seeds] [-v]
balance: $(CORE) $(MCG) hal/hal_balance.c
	$(CC) $(CFLAGS) $(MCD) $(MC) $(INC) $^ -o $@ -lm

# The Pico's way of drawing a frame, on the Mac, two threads for the two cores (developer test): ./cores [frames] [seed]
# exits 1 on a difference. ./cores --writes lists the variables game_draw writes (shared by the cores).
cores: $(CORE) $(MCG) hal/hal_cores.c
	$(CC) $(CFLAGS) -DTEST_MENU_BUTTONS -DGAME_CORES=2 $(MCD) $(MCT) $(MC) $(INC) $^ -o $@

# The board's save storage (core/flashstore.c) on a simulated NOR flash: ./flash [rounds] [seed] exits 1 on a failure.
flash: core/flashstore.c hal/hal_flash.c
	$(CC) $(CFLAGS) $(INC) $^ -o $@

# The game's own tests on that storage instead of the RAM one (saves, albums, photos, journals): same pictures.
headless-mc-flash: $(CORE) $(MCG) core/flashstore.c hal/hal_headless.c
	$(CC) $(CFLAGS) -DTEST_MENU_BUTTONS -DSVC_FLASHSIM $(MCD) $(MCT) $(MC) $(INC) $^ -o $@

shots-flash: $(CORE) $(MCG) core/flashstore.c hal/hal_shots.c
	$(CC) $(CFLAGS) -DSVC_FLASHSIM $(MCD) $(MCT) $(MC) $(INC) $^ -o $@

# Everything the Pico host rests on that can be tested without a board. The firmware itself:
#   export PICO_SDK_PATH=...; cmake -S pico -B build-pico && cmake --build build-pico   (see PICO.md)
test-pico: cores flash headless-mc-flash shots-flash
	./flash
	./cores 3000 1 | tail -2
	./cores 3000 2 | tail -1
	./headless-mc-flash 3000 1 | head -1
	./shots-flash /tmp/mc-shots-flash | tail -1

# Map pictures of a saved world, to share (reads ./saves, never writes): ./isomap -h
# One ray per pixel and a 176-column window: pieces up to 160 blocks across.
isomap: $(CORE) $(MCG) hal/hal_isomap.c
	$(CC) $(CFLAGS) -DMC_SCALE=1 -DMC_ADAPT=1 -DWIN=176 $(INC) $^ -o $@ -lz

# CPU estimate: same game built for the Pico 2's core (Cortex-M33), run under QEMU.
# brew install qemu arm-none-eabi-gcc     (see hal/hal_qemu.c for what is measured)
ARMCC   := arm-none-eabi-gcc
ARMFLAGS := -O2 -std=c11 -Wall -Wextra -mcpu=cortex-m33 -mthumb -mfloat-abi=hard -mfpu=fpv5-sp-d16 \
            -ffreestanding -fno-tree-loop-distribute-patterns -nostdlib -nostartfiles \
            -Ihal/qemu/include -T hal/qemu/link.ld
QEMU    := qemu-system-arm -M mps2-an505 -display none -monitor none -serial none \
           -semihosting-config enable=on,target=native -icount shift=0 -kernel

qemu-fp.elf: core/gfx.c $(FPG) hal/hal_qemu.c
	$(ARMCC) $(ARMFLAGS) $(FP) $(INC) $^ -o $@ -lgcc

# Starts straight in a survival world (no title screen) so gameplay frames are measured.
qemu-mc.elf: core/gfx.c $(MCG) hal/hal_qemu.c
	$(ARMCC) $(ARMFLAGS) -DMC_AUTOSTART=1 $(MCD) $(MC) $(INC) $^ -o $@ -lgcc

# The cost of flowing water alone, during a flood (see water_bench in hal/hal_qemu.c).
qemu-mc-water.elf: core/gfx.c $(MCG) hal/hal_qemu.c
	$(ARMCC) $(ARMFLAGS) -DMC_AUTOSTART=1 -DMC_WATER_BENCH $(MCD) $(MC) $(INC) $^ -o $@ -lgcc

qemu-iso.elf: core/gfx.c $(ISO) hal/hal_qemu.c
	$(ARMCC) $(ARMFLAGS) $(INC) $^ -o $@ -lgcc

cpu-fp: qemu-fp.elf
	$(QEMU) $<

cpu-mc: qemu-mc.elf
	$(QEMU) $<

cpu-mc-water: qemu-mc-water.elf
	$(QEMU) $<

cpu: qemu-iso.elf
	$(QEMU) $<

test: headless
	./headless 3000 1
	./headless 3000 2 > /dev/null && echo "seed 2 ok"
	./headless 3000 3 > /dev/null && echo "seed 3 ok"

test-fp: headless-fp
	./headless-fp 3000 1
	./headless-fp 3000 2 > /dev/null && echo "seed 2 ok"
	./headless-fp 3000 3 > /dev/null && echo "seed 3 ok"

test-mc: headless-mc headless-mc-night shots doors grave title places names balance wonders diary report alloc night craft sound whole
	games/mc/lint-ui.sh
	./balance | tail -1
	./headless-mc 3000 1
	./headless-mc 3000 2 > /dev/null && echo "seed 2 ok"
	./headless-mc 3000 3 > /dev/null && echo "seed 3 ok"
	./headless-mc-night 6000 4 | head -1
	./headless-mc-night 6000 5 | head -1
	./shots /tmp/mc-shots | tail -1
	./doors
	./grave
	./title
	./places
	./names | tail -1
	./wonders
	./diary /tmp/mc-diary.bin
	./report /tmp/mc-diary.bin | head -3
	./alloc | tail -1
	./night
	./craft
	./sound
	./whole /tmp/mc-whole | tail -1

clean:
	rm -f whole craft sound album cover night alloc diary report cores flash headless-mc-flash shots-flash headless sdl headless-fp sdl-fp headless-mc headless-mc-night sdl-mc shots doors grave title places names qemu-fp.elf qemu-mc.elf qemu-mc-water.elf qemu-iso.elf frame.ppm

# Always rebuild (takes a second) so changing FP=... is never silently ignored.
.PHONY: whole craft sound album cover night alloc diary report cores flash headless-mc-flash shots-flash test-pico web-mc all test test-fp test-mc clean cpu cpu-fp cpu-mc cpu-mc-water headless sdl headless-fp sdl-fp headless-mc headless-mc-night sdl-mc shots doors grave title places names \
        qemu-fp.elf qemu-mc.elf qemu-mc-water.elf qemu-iso.elf
