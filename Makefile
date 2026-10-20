CC      ?= cc
CFLAGS  ?= -O2 -std=c11 -Wall -Wextra
INC     := -Iinclude -Icore -Ihal
CORE    := core/gfx.c core/budget.c core/runner.c
ISO     := games/iso/iso.c
FPG     := games/fp/fp.c
LKG     := $(wildcard games/lightkeep/*.c)

# First-person knobs, e.g.  make sdl-fp FP="-DFP_VIEW_W=240 -DFP_VIEW_H=160"
# Faster display link:      make sdl-fp FP="-DSPI_HZ=62500000u"
FP      ?=
# Block-world game knobs, e.g.  make sdl-lk LK="-DLK_VIEW_W=240 -DLK_VIEW_H=160"
LK      ?=
# LIGHTKEEP draws in strips: no framebuffer (the LCD keeps the picture), see GAME_STRIPS in include/game.h
LKD     := -DGAME_STRIPS
# the window's (and the web page's) title: the game's name, as GAME_TITLE in games/lightkeep/lightkeep.h
LKW     := -DWINDOW_TITLE='"LIGHTKEEP"'
# test builds: every save is read back and compared with the edit table
LKT     := -DSAVE_VERIFY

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
headless-lk: $(CORE) $(LKG) hal/hal_headless.c
	$(CC) $(CFLAGS) -DTEST_MENU_BUTTONS $(LKD) $(LKT) $(LK) $(INC) $^ -o $@
	$(RAM_CHECK)

# Same, with 40-second days starting at dusk: nights, monsters and torches get tested.
headless-lk-night: $(CORE) $(LKG) hal/hal_headless.c
	$(CC) $(CFLAGS) -DTEST_MENU_BUTTONS -DLK_DAY_LEN=1200 -DLK_START_TOD=650 $(LKD) $(LKT) $(LK) $(INC) $^ -o $@
	$(RAM_CHECK)

# Keyboard + mouse mapped onto the two sticks (SDL_STICKS), plus any gamepad.
sdl-lk: $(CORE) $(LKG) hal/hal_sdl.c
	$(CC) $(CFLAGS) -DSDL_STICKS $(LKD) $(LKW) $(LK) $(INC) $^ -o $@ $$(sdl2-config --cflags --libs)
	$(RAM_CHECK)

# Browser build (brew install emscripten): make web-lk, then serve build-web/ (see WEB.md).
# gnu11 because EM_ASM needs it; saves persist in IndexedDB.
web-lk: $(CORE) $(LKG) hal/hal_sdl.c
	mkdir -p build-web
	emcc -O2 -std=gnu11 -DSDL_STICKS $(LKD) $(LKW) $(LK) $(INC) $^ -o build-web/index.html -sUSE_SDL=2 \
	  -sALLOW_MEMORY_GROWTH -sEXPORTED_RUNTIME_METHODS=FS -sEXPORTED_FUNCTIONS=_main,_lk_fs_ready -lidbfs.js

# Screenshots of a scripted LIGHTKEEP session (developer tool): ./shots [dir] writes PPM files.
shots: $(CORE) $(LKG) hal/hal_shots.c
	$(CC) $(CFLAGS) $(LKD) $(LKT) $(LK) $(INC) $^ -o $@

# The photo album's grid (developer test): ./grid exits 1 on a failure.
grid: $(CORE) $(LKG) hal/hal_grid.c
	$(CC) $(CFLAGS) $(LKD) $(LKT) $(LK) $(INC) $^ -o $@

# Door rules checked through the real input path (developer test): ./doors exits 1 on a failure.
doors: $(CORE) $(LKG) hal/hal_doors.c
	$(CC) $(CFLAGS) $(LKD) $(LKT) $(LK) $(INC) $^ -o $@

# Grave rules checked through the real input path (developer test): ./grave exits 1 on a failure.
grave: $(CORE) $(LKG) hal/hal_grave.c
	$(CC) $(CFLAGS) $(LKD) $(LKT) $(LK) $(INC) $^ -o $@

# The picture behind the title menus (developer test): ./title [dir] exits 1 on a failure, dir: PPM shots.
title: $(CORE) $(LKG) hal/hal_title.c
	$(CC) $(CFLAGS) $(LKD) $(LKT) $(LK) $(INC) $^ -o $@

# Getting home (places, the arrow, the way back, beds) through the real input path: ./places [dir] exits 1 on a failure.
places: $(CORE) $(LKG) hal/hal_places.c
	$(CC) $(CFLAGS) $(LKD) $(LKT) $(LK) $(INC) $^ -o $@

# Names (ideas, the letter entry completing words, a keyboard typing) through the real input path: ./names [dir] exits 1 on a failure.
names: $(CORE) $(LKG) hal/hal_names.c
	$(CC) $(CFLAGS) $(LKD) $(LKT) $(LK) $(INC) $^ -o $@

# The wonders and their lights through the real input path: ./wonders [dir] exits 1 on a failure, dir: PPM shots.
wonders: $(CORE) $(LKG) hal/hal_wonders.c
	$(CC) $(CFLAGS) $(LKD) $(LKT) $(LK) $(INC) $^ -o $@ -lm

# The play diary through the real input path: ./diary [out.bin] exits 1 on a failure; out.bin: its blob, for ./report.
diary: $(CORE) $(LKG) hal/hal_diary.c
	$(CC) $(CFLAGS) $(LKD) $(LKT) $(LK) $(INC) $^ -o $@ -lm

# What the play diary says (saves/blob16.bin, or a file; --hex: the Pico's "blob 16" over USB): ./report [-h]
# The trail (what a visit did, in order) through the real input path: ./trail [out.bin], for ./report --trail.
trail: $(CORE) $(LKG) hal/hal_trail.c
	$(CC) $(CFLAGS) $(LKD) $(LKT) $(LK) $(INC) $^ -o $@ -lm

report: hal/hal_report.c hal/hal_report_trail.c games/lightkeep/items.c
	$(CC) $(CFLAGS) $(INC) $^ -o $@

# The player's plan and the allocator (the driver each visit leads with): a walk-forward model against bands, then
# visits through the real input path: ./alloc exits 1 on a failure.
alloc: $(CORE) $(LKG) hal/hal_alloc.c
	$(CC) $(CFLAGS) $(LKD) $(LKT) $(LK) $(INC) $^ -o $@ -lm

# The night sky (the moon, stars, a falling star and its crater), travel by light, the music's scales and the
# welcome's LAST TIME line, through the real input path: ./night [dir] exits 1 on a failure, dir: PPM shots.
night: $(CORE) $(LKG) hal/hal_night.c
	$(CC) $(CFLAGS) $(LKD) $(LKT) $(LK) $(INC) $^ -o $@ -lm

# The craft pass (milestone 6): the textures' shading and value, the sky, the night, the hand, the logo, motion, sound,
# ambience and the colour roles under simulated colour-blindness, against LIGHTKEEP.md's bands: ./craft [dir] exits 1 on a failure.
craft: $(CORE) $(LKG) hal/hal_craft.c
	$(CC) $(CFLAGS) $(LKD) $(LKT) $(LK) $(INC) $^ -o $@ -lm

# One game (milestone 8): one mood for the picture and the sound, each act answered by sound and motion, the creatures
# at the world's texel size, the water, the presses for common tasks and the motion of every screen change: ./whole [dir].
whole: $(CORE) $(LKG) hal/hal_whole.c
	$(CC) $(CFLAGS) $(LKD) $(LKT) $(LK) $(INC) $^ -o $@ -lm

# The pets' bond (mobs.c): how it grows, each stage said once and seen in what the pet does: ./pets exits 1 on a failure.
vaults: $(CORE) $(LKG) hal/hal_vault_play.c
	$(CC) $(CFLAGS) $(LKD) $(LKT) $(LK) $(INC) $^ -o $@ -lm

keeps: $(CORE) $(LKG) hal/hal_keep_play.c
	$(CC) $(CFLAGS) $(LKD) $(LKT) $(LK) $(INC) $^ -o $@ -lm

# The forever layers (marches.c): works, the deal, claims, roads, charters, settling, the save: ./marches exits 1 on a failure.
marches: $(CORE) $(LKG) hal/hal_marches.c
	$(CC) $(CFLAGS) $(LKD) $(LKT) $(LK) $(INC) $^ -o $@ -lm

# The frontier's ruins (ruins.c): the fork, the pit's jumps and fall, the room, the trap or a pickaxe: ./ruins exits 1 on a failure.
ruins: $(CORE) $(LKG) hal/hal_ruins.c
	$(CC) $(CFLAGS) $(LKD) $(LKT) $(LK) $(INC) $^ -o $@ -lm

pets: $(CORE) $(LKG) hal/hal_pets.c
	$(CC) $(CFLAGS) $(LKD) $(LKT) $(LK) $(INC) $^ -o $@ -lm

# The soundtrack (milestone 7): every sound's loudness by category, the key, DC, low end and aliasing, the composer's
# melodies over 300 pieces, the duck, distance, the cave's echo and the limiter: ./sound [dir] exits 1 on a failure, dir: WAVs.
sound: $(CORE) $(LKG) hal/hal_sound.c
	$(CC) $(CFLAGS) $(LKD) $(LKT) $(LK) $(INC) $^ -o $@ -lm

# The soundtrack as an album to listen to (ALBUM.md): the game's composer, arranged into 12 tracks and rendered
# at 44.1 kHz stereo with its loudness, peak and key bands: ./album [dir] (default soundtrack/), exits 1 on a failure.
album: $(CORE) $(LKG) hal/hal_album.c
	$(CC) $(CFLAGS) $(LKD) $(LK) $(INC) $^ -o $@ -lm

# The album's cover, a scene staged in a world and drawn by the game's own renderer (ALBUM.md): ./cover out.ppm
cover: $(CORE) $(LKG) hal/hal_cover.c
	$(CC) $(CFLAGS) -DLK_EDIT_CAP=65000 -DWIN=176 -DLK_MAX_DIST=64 $(LKD) $(LK) $(INC) $^ -o $@ -lm

# The caves as a player meets them (air, passage width, rooms, systems, open to the sky): ./caves [seeds]
caves: $(CORE) $(LKG) hal/hal_caves.c
	$(CC) $(CFLAGS) $(LKD) $(LK) $(INC) $^ -o $@ -lm

# The backtest of the wonders: hundreds of seeds through the world generation, against target bands: ./balance [seeds] [-v]
balance: $(CORE) $(LKG) hal/hal_balance.c hal/hal_keeps.c hal/hal_vaults.c hal/hal_frontier.c hal/hal_works.c
	$(CC) $(CFLAGS) $(LKD) $(LK) $(INC) $^ -o $@ -lm

# The Pico's way of drawing a frame, on the Mac, two threads for the two cores (developer test): ./cores [frames] [seed]
# exits 1 on a difference. ./cores --writes lists the variables game_draw writes (shared by the cores).
cores: $(CORE) $(LKG) hal/hal_cores.c
	$(CC) $(CFLAGS) -DTEST_MENU_BUTTONS -DGAME_CORES=2 $(LKD) $(LKT) $(LK) $(INC) $^ -o $@

# The board's save storage (core/flashstore.c) on a simulated NOR flash: ./flash [rounds] [seed] exits 1 on a failure.
flash: core/flashstore.c hal/hal_flash.c
	$(CC) $(CFLAGS) $(INC) $^ -o $@

# The game's own tests on that storage instead of the RAM one (saves, albums, photos, journals): same pictures.
headless-lk-flash: $(CORE) $(LKG) core/flashstore.c hal/hal_headless.c
	$(CC) $(CFLAGS) -DTEST_MENU_BUTTONS -DSVC_FLASHSIM $(LKD) $(LKT) $(LK) $(INC) $^ -o $@

shots-flash: $(CORE) $(LKG) core/flashstore.c hal/hal_shots.c
	$(CC) $(CFLAGS) -DSVC_FLASHSIM $(LKD) $(LKT) $(LK) $(INC) $^ -o $@

# Everything the Pico host rests on that can be tested without a board. The firmware itself:
#   export PICO_SDK_PATH=...; cmake -S pico -B build-pico && cmake --build build-pico   (see PICO.md)
test-pico: cores flash headless-lk-flash shots-flash
	./flash
	./cores 3000 1 | tail -2
	./cores 3000 2 | tail -1
	./headless-lk-flash 3000 1 | head -1
	./shots-flash /tmp/lk-shots-flash | tail -1

# Map pictures of a saved world, to share (reads ./saves, never writes): ./isomap -h
# One ray per pixel and a 176-column window: pieces up to 160 blocks across.
isomap: $(CORE) $(LKG) hal/hal_isomap.c
	$(CC) $(CFLAGS) -DLK_SCALE=1 -DLK_ADAPT=1 -DWIN=176 $(INC) $^ -o $@ -lz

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
qemu-lk.elf: core/gfx.c $(LKG) hal/hal_qemu.c
	$(ARMCC) $(ARMFLAGS) -DLK_AUTOSTART=1 $(LKD) $(LK) $(INC) $^ -o $@ -lgcc

# The cost of flowing water alone, during a flood (see water_bench in hal/hal_qemu.c).
qemu-lk-water.elf: core/gfx.c $(LKG) hal/hal_qemu.c
	$(ARMCC) $(ARMFLAGS) -DLK_AUTOSTART=1 -DLK_WATER_BENCH $(LKD) $(LK) $(INC) $^ -o $@ -lgcc

qemu-iso.elf: core/gfx.c $(ISO) hal/hal_qemu.c
	$(ARMCC) $(ARMFLAGS) $(INC) $^ -o $@ -lgcc

cpu-fp: qemu-fp.elf
	$(QEMU) $<

cpu-lk: qemu-lk.elf
	$(QEMU) $<

cpu-lk-water: qemu-lk-water.elf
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

test-lk: headless-lk headless-lk-night caves shots doors grave title places names balance wonders diary trail report alloc night craft sound whole pets vaults keeps ruins marches
	games/lightkeep/lint-ui.sh
	./balance | tail -1
	./balance --ruins | tail -1 | grep PASS
	./balance --siege | tail -1 | grep PASS
	./headless-lk 3000 1
	./headless-lk 3000 2 > /dev/null && echo "seed 2 ok"
	./headless-lk 3000 3 > /dev/null && echo "seed 3 ok"
	./headless-lk-night 6000 4 | head -1
	./headless-lk-night 6000 5 | head -1
	./shots /tmp/lk-shots | tail -1
	./caves | tail -2
	./doors
	./grave
	./title
	./places
	./names | tail -1
	./wonders
	./diary /tmp/lk-diary.bin
	./trail /tmp/lk-trail.bin
	./report /tmp/lk-diary.bin | head -3
	./alloc | tail -1
	./night
	./craft
	./sound
	./whole /tmp/lk-whole | tail -1
	./pets
	./vaults
	./keeps
	./ruins
	./marches

clean:
	rm -f vaults keeps ruins marches trail whole pets craft sound album cover night alloc diary report cores flash headless-lk-flash shots-flash headless sdl headless-fp sdl-fp headless-lk headless-lk-night sdl-lk shots doors grave title places names qemu-fp.elf qemu-lk.elf qemu-lk-water.elf qemu-iso.elf frame.ppm

# Always rebuild (takes a second) so changing FP=... is never silently ignored.
.PHONY: vaults keeps ruins marches whole pets craft sound album cover night alloc diary report cores flash headless-lk-flash shots-flash test-pico web-lk all test test-fp test-lk clean cpu cpu-fp cpu-lk cpu-lk-water headless sdl headless-fp sdl-fp headless-lk headless-lk-night sdl-lk shots doors grave title places names \
        qemu-fp.elf qemu-lk.elf qemu-lk-water.elf qemu-iso.elf
