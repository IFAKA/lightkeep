CC      ?= cc
CFLAGS  ?= -O2 -std=c11 -Wall -Wextra -fno-common
INC     := -Iinclude -Icore -Ihal
CORE    := core/gfx.c core/budget.c core/runner.c
ISO     := games/iso/iso.c
FPG     := games/fp/fp.c
LKG     := $(wildcard games/lightkeep/*.c)
KYG     := $(wildcard games/kyan/*.c)
# make sdl-lk HOTEL=1 (or headless-lk, pico-play): the HOTEL flavour of the engine (games/hotel, SPEC.md there): LK_HOTEL, and its generator is linked in
ifeq ($(HOTEL),1)
LKG     += $(wildcard games/hotel/*.c)
endif
# HX: HOTEL=1 gives the Pico-side images and test-pico's tools a name of their own (build/hotel-picoplay-auto.elf, build/hotel-cores), and its own
# object directory, so the two flavours never share an output or flip each other's objects
HX      := $(if $(HOTEL),hotel-)

# First-person knobs, e.g.  make sdl-fp FP="-DFP_VIEW_W=240 -DFP_VIEW_H=160"
# Faster display link:      make sdl-fp FP="-DSPI_HZ=62500000u"
FP      ?=
# Block-world game knobs, e.g.  make sdl-lk LK="-DLK_VIEW_W=240 -DLK_VIEW_H=160"
LK      ?=
# LIGHTKEEP draws in strips: no framebuffer (the LCD keeps the picture), see GAME_STRIPS in include/game.h
# The board's clock (pico/CMakeLists.txt CPU_MHZ): pico-play's default --mhz follows it.
BOARD_MHZ := 250
# The frame governor (render.c, PICO.md) is on for the board and its models: its budget follows the clock.
GOV     := -DLK_GOV=1 -DLK_MHZ=$(BOARD_MHZ)
LKD     := -DGAME_STRIPS
ifeq ($(HOTEL),1)
LKD     += -DLK_HOTEL
endif
# the window's (and the web page's) title: the game's name, as GAME_TITLE in games/lightkeep/lightkeep.h
LKW     := -DWINDOW_TITLE='"LIGHTKEEP"'
ifeq ($(HOTEL),1)
LKW     := -DWINDOW_TITLE='"HOTEL"'
endif
# test builds: every save is read back and compared with the edit table
LKT     := -DSAVE_VERIFY

# Every binary goes to build/ (git-ignored); run them from the repo root, e.g. build/whole.
# Each source is compiled once per flag set (a variant, below) into build/obj/<variant>/, with its header
# dependencies, so after an edit only what changed is rebuilt, and every build runs on all cores.
B       := build
O       := $(B)/obj$(if $(HOTEL),-hotel)
# The files live in build.noindex, a folder Spotlight never indexes (by its name), and build links to it; a tree
# that already has a plain build/ keeps it until `make clean`.
$(shell [ -e $(B) ] || [ -L $(B) ] || { mkdir -p $(B).noindex && ln -s $(B).noindex $(B); })
NPROC   := $(shell sysctl -n hw.ncpu 2>/dev/null || nproc 2>/dev/null || echo 4)
SDLC    := $(shell sdl2-config --cflags 2>/dev/null)
SDLL    := $(shell sdl2-config --libs 2>/dev/null)

# ccache (when it is installed and runs): every compile (host objects, and the Arm objects) goes through one cache shared
# by all lanes, outside the worktrees, so a new lane compiles only what no lane has compiled yet. Linking is never cached.
# The compiler's version text is part of the key (the cc shim's file never changes when Xcode does). NOCCACHE=1 turns it off.
CCACHE  := $(if $(NOCCACHE),,$(shell command -v ccache >/dev/null 2>&1 && ccache --version >/dev/null 2>&1 && echo ccache))
export CCACHE_DIR ?= $(HOME)/.cache/ccache-lk
export CCACHE_MAXSIZE ?= 20G
export CCACHE_COMPILERCHECK ?= string:$(shell $(CC) --version 2>&1 | tr '\n' ' ')

# A change of compiler or knobs (CC, CFLAGS, LK, FP) rebuilds everything: every object depends on this stamp.
STAMP   := $(O)/flags
FINGER  := $(CC) $(CFLAGS) | $(LK) | $(FP)$(if $(HOTEL), | HOTEL=$(HOTEL))
$(shell mkdir -p $(O); echo '$(FINGER)' | cmp -s - $(STAMP) || echo '$(FINGER)' > $(STAMP))

# The variants: a name and its flags.
V_plain :=
V_sdl   := $(SDLC)
V_fp    := $(FP)
V_fpsdl := $(FP) $(SDLC)
# (LK_DEV: the developer capabilities, creative worlds; the checks start them. Not LK_DEV_MENU: build/title and
# build/shots still look at the shipping new-world screen)
V_t     := -DLK_DEV $(LKD) $(LKT) $(LK)
# the test build also taps START / SELECT now and then, so menus are exercised
V_tm    := -DTEST_MENU_BUTTONS $(V_t)
# same, with 40-second days starting at dusk: nights, monsters and torches get tested
V_tn    := -DTEST_MENU_BUTTONS -DLK_DAY_LEN=1200 -DLK_START_TOD=650 $(V_t)
V_p     := $(LKD) $(LK)
V_cover := -DLK_EDIT_CAP=65000 -DWIN=176 -DLK_MAX_DIST=64 $(LKD) $(LK)
V_cores := -DTEST_MENU_BUTTONS -DGAME_CORES=2 $(V_t)
# the frame governor on, in a world at once (build/gov); and at dusk (build/gov-night: prof.sh's night)
V_gov   = $(GOV) -DLK_AUTOSTART=1 $(V_t)
V_chunk = -DLK_PROBE -DLK_GOV_FIX=0 -DLK_AUTO_MODE=MODE_CREATIVE $(V_gov)
V_chunkcave = -DLK_PROBE -DLK_GOV_FIX=0 -DLK_AUTO_MODE=MODE_SURVIVAL -DLK_AUTO_CAVE -include hal/chunk_seed.h -DLK_AUTO_SEED=lk_chunk_seed $(V_gov)
V_govn  = -DLK_START_TOD='(LK_DAY_LEN*17/20)' $(V_gov)
V_tmf   := -DTEST_MENU_BUTTONS -DSVC_FLASHSIM $(V_t)
V_tf    := -DSVC_FLASHSIM $(V_t)
# keyboard + mouse mapped onto the two sticks (SDL_STICKS), plus any gamepad
V_lksdl := -DSDL_STICKS $(LKD) $(LKW) $(LK) $(SDLC)
# make sdl-lk DEV=1: the window game with creative (own objects; the shipping ones stay)
V_lksdldev := -DLK_DEV -DLK_DEV_MENU $(V_lksdl)
# one ray per pixel and a 176-column window: map pieces up to 160 blocks across
V_map   := -DLK_SCALE=1 -DLK_ADAPT=1 -DWIN=176
V_vis   := -DLK_VISREC $(V_t)
V_vis1  := -DLK_SCALE=1 -DLK_ADAPT=1 $(V_vis)
V_shell := -DLK_SHELLREC -DLK_NOSUNMAP $(V_t)
V_shellm := -DLK_SHELLREC $(V_t)
# KYAN (games/kyan): the match game forked from LIGHTKEEP's engine; ky = checks, kysdl = the window
V_ky    := $(LKD) $(LK)
V_kysdl := -DSDL_STICKS $(LKD) -DWINDOW_TITLE='"KYAN"' $(LK) $(SDLC)
VARIANTS := hot hotkeys ky kysdl vis vis1 shell shellm plain sdl fp fpsdl t gov govn chunk chunkcave tm tn p cover cores tmf tf lksdl lksdldev map
V_hot   := -DLK_HOTEL $(V_t)
# the HOTEL keys check: hal/hal_sdl.c compiled into the driver with the test seam (HK_TEST), SDL's dummy video driver
V_hotkeys := -DHK_TEST -DSDL_STICKS -DWINDOW_TITLE='"HOTEL"' $(V_hot) $(SDLC)

define VARIANT
$(O)/$(1)/%.o: %.c $(STAMP)
	@mkdir -p $$(@D)
	$$(CCACHE) $$(CC) $$(CFLAGS) $$(V_$(1)) $$(INC) -MMD -MP -c $$< -o $$@
endef
$(foreach v,$(VARIANTS),$(eval $(call VARIANT,$(v))))
-include $(shell find $(O) -name '*.d' 2>/dev/null)

# objects of sources $(2) in variant $(1)
o = $(patsubst %.c,$(O)/$(1)/%.o,$(2))

# A tool: $(call TOOL,name,variant,sources,extra libs)
define TOOL
$(B)/$(1): $(call o,$(2),$(3))
	$$(CC) $$^ -o $$@ -lm $(4)
endef
# A game build: the same, then over the RAM budget the binary is deleted and make fails.
define GAME
$(B)/$(1): $(call o,$(2),$(3))
	$$(CC) $$^ -o $$@ -lm $(4)
	$$@ --ram-check || { rm -f $$@; exit 1; }
endef
tool = $(eval $(call TOOL,$(1),$(2),$(3),$(4)))
game = $(eval $(call GAME,$(1),$(2),$(3),$(4)))
LKT_ = $(CORE) $(LKG)

# ---------- the games (Mac window: brew install sdl2) ----------
$(call game,headless,plain,$(CORE) $(ISO) hal/hal_headless.c)
$(call game,sdl,sdl,$(CORE) $(ISO) hal/hal_sdl.c,$(SDLL))
$(call game,headless-fp,fp,$(CORE) $(FPG) hal/hal_headless.c)
$(call game,sdl-fp,fpsdl,$(CORE) $(FPG) hal/hal_sdl.c,$(SDLL))
$(call game,headless-lk,tm,$(LKT_) hal/hal_headless.c)
$(call game,headless-lk-night,tn,$(LKT_) hal/hal_headless.c)
ifeq ($(DEV),1)
$(call game,sdl-lk,lksdldev,$(LKT_) hal/hal_sdl.c,$(SDLL))
else
$(call game,sdl-lk,lksdl,$(LKT_) hal/hal_sdl.c,$(SDLL))
endif
# KYAN: make sdl-kyan (window), make headless-kyan (scripted match, state hashes, dirty rects == full render)
$(call game,headless-kyan,ky,$(CORE) $(KYG) hal/hal_kyan.c)
$(call game,sdl-kyan,kysdl,$(CORE) $(KYG) hal/hal_sdl.c hal/hal_coopnet.c,$(SDLL))
$(call game,kyan-pair,ky,$(CORE) $(KYG) hal/hal_kyancoop.c hal/hal_coopnet.c)
# build/sdl-lk-dev: the same window game with the developer tooling, beside the shipping build/sdl-lk (./dev.sh play)
$(call game,sdl-lk-dev,lksdldev,$(LKT_) hal/hal_sdl.c,$(SDLL))

# ---------- LIGHTKEEP's checks, each through the real input path; each exits 1 on a failure ----------
# build/shots [dir]: PPM screenshots of a scripted session (every screen)
$(call tool,shots,t,$(LKT_) hal/hal_shots.c)
# build/grid: the photo album's grid
$(call tool,grid,t,$(LKT_) hal/hal_grid.c)
# build/hotelgen: HOTEL's floor generator (games/hotel/hotel.c) over 100 seeds x floors 1..8: same blocks every run, each of the 3 lanes
# walkable from the stairs down to the stairs up, no sky reachable, creature rooms at the SPEC chances (3 sigma)
$(call tool,hotelgen,plain,games/hotel/hotel.c games/hotel/senses.c games/hotel/creature.c games/hotel/tools.c games/hotel/book.c games/hotel/look.c games/hotel/body.c games/hotel/team.c hal/hal_hotelgen.c)
# build/hotelrun: a bot plays HOTEL nights (no engine, no drawing) with no tools, the best two tools, random two tools: floors climbed a night, the pairs
# of tools none always best, the loot weight cap, every wedge-shelter case, the clock (games/hotel/tools.c)
$(call tool,hotelrun,plain,games/hotel/hotel.c games/hotel/senses.c games/hotel/creature.c games/hotel/tools.c games/hotel/book.c games/hotel/look.c games/hotel/body.c games/hotel/team.c hal/hal_hotelrun.c)
# build/hotelteam: HOTEL for 1 to 4 players (games/hotel/team.c): the five jobs (hold, lure, parallel tests, split light, carry) on the real core, and a paper model of
# the nights on real floors that judges them (team of 2 climbs 25-60% more floors than 1, 3 40-90%, 4 at most 3 + 25%; solo still climbs 2.5+). The model's numbers are one table.
$(call tool,hotelteam,plain,games/hotel/hotel.c games/hotel/senses.c games/hotel/creature.c games/hotel/tools.c games/hotel/book.c games/hotel/look.c games/hotel/body.c games/hotel/team.c hal/hal_hotelteam.c)
# build/hotelnet: HOTEL's net layer (games/hotel/net.c, NET.md) over a line with 100 ms delay, jitter, reordering and 5% loss: two peers end with the same creatures
# (the host decides), bytes a second, late join, reconnect. No engine.
$(call tool,hotelcrew,plain,games/hotel/hotel.c games/hotel/senses.c games/hotel/creature.c games/hotel/tools.c games/hotel/book.c games/hotel/look.c games/hotel/body.c games/hotel/team.c hal/hal_hotelcrew.c)
# build/hotelcrew: the team on the real core frame by frame (a bot for 1 to 4 players: lure, hold, pair, carry), against build/hotelteam's paper table and the bands in SPEC.md
$(call tool,hotelnet,plain,games/hotel/net.c hal/hal_hotelnet.c)
# build/hotelmind: HOTEL's four laws and creature minds (games/hotel/senses.c, creature.c, play.c) in scripted scenes on a built floor, in the HOTEL flavour of
# the engine whatever HOTEL is (variant hot): a sound-pull one goes to a far bell and tires of it, light fear/pull, memory, no catch before the sign,
# the same frame hash twice, the kind mix at the paper model's odds (3 sigma)
$(call tool,hotelmind,hot,$(CORE) $(wildcard games/lightkeep/*.c) $(wildcard games/hotel/*.c) hal/hal_hotelmind.c)
# build/hotelpair: two real HOTEL games (the whole engine each, two processes, a socket pair with delay, jitter and loss under games/hotel/net.c, bots on the real
# buttons) as one team: late join, a gate held by one player for the other, the creatures in step, the bytes a second (games/hotel/party.c, NET.md)
$(call tool,hotelpair,hot,$(CORE) $(wildcard games/lightkeep/*.c) $(wildcard games/hotel/*.c) hal/hal_hotelpair.c)
# build/hotelflow: HOTEL's flow with the real buttons: title, ENTER, the locker, a night, dawn, the save and its load, the roof and a new hotel
$(call tool,hotelflow,hot,$(CORE) $(wildcard games/lightkeep/*.c) $(wildcard games/hotel/*.c) hal/hal_hotelflow.c)
# build/hotelkeys: HOTEL's keyboard and mouse proved through the real SDL host (hal/hal_sdl.c with a test seam, SDL events pushed as in play, the dummy video
# driver): every scancode and every pair of inputs builds what games/hotel/keys.c says; each row of the contract in play; in every menu the play keys, the wheel
# and the clicks change nothing and the menu keys and the screen's opener work
$(B)/hotelkeys: $(call o,hot,$(CORE) $(wildcard games/lightkeep/*.c) $(wildcard games/hotel/*.c)) $(call o,hotkeys,hal/hal_hotelkeys.c)
	$(CC) $^ -o $@ -lm $(SDLL)
# build/hotellook: HOTEL's look and sound (step 10: games/hotel/look.c, body.c, audio.c's hotel voices): the faces differ by seed and are the same twice, rooms
# differ and each has its one wrong thing, the pictures differ by seed and floor, bodies differ by seed and are the same by seed and never say the sense, each
# voice is not silent, not clipped, in its loudness band; no music (variant hot; --shots DIR: pictures)
$(call tool,hotellook,hot,$(CORE) $(wildcard games/lightkeep/*.c) $(wildcard games/hotel/*.c) hal/hal_hotellook.c)
# make HOTEL=1 build/hotelwalk [dir]: the HOTEL start path by the real input path (boot into the hub, walk a lane, climb), PPM shots; not in test-lk
ifeq ($(HOTEL),1)
$(call tool,hotelwalk,t,$(LKT_) hal/hal_hotelwalk.c)
endif
# build/doors, build/grave: door and grave rules
# build/visset: how many blocks a photo's rays touch (what a sparse 'visible shell' would store); measurement only
$(call tool,visset,vis,$(LKT_) hal/hal_visset.c)
# build/visset1: the same with one ray per pixel (an upper bound: every pixel's own first hit)
$(call tool,visset1,vis1,$(LKT_) hal/hal_visset.c)
# build/shell: photos taken (the shell recorded by the second drawing, render_rec.c) and opened from the shell: pixel for pixel the old way's
$(call tool,shell,t,$(LKT_) hal/hal_shell.c)
# build/rush: every photo taken, in a hurry or in any scene (both modes, every slot, a window whole or arriving), has its shell and opens by it (and a click while one is stored is refused, not half taken)
$(call tool,rush,t,$(LKT_) hal/hal_rush.c)
$(call tool,doors,t,$(LKT_) hal/hal_doors.c)
$(call tool,grave,t,$(LKT_) hal/hal_grave.c)
# build/title [dir]: the picture behind the title menus
$(call tool,title,t,$(LKT_) hal/hal_title.c)
# build/gov SCENE: the frame governor holds the budget and does not flicker (hal/hal_gov.c)
$(call game,gov,gov,$(LKT_) hal/hal_gov.c)
$(call game,gov-night,govn,$(LKT_) hal/hal_gov.c)
# build/chunk SCENE [frames] [dir]: a walk or flight never shows a column inside the view that is not made yet (hal/hal_chunk.c)
$(call game,chunk,chunk,$(LKT_) hal/hal_chunk.c)
# build/chunkcave SCENE: the same walk in survival, starting in a cave room (CHUNK_SEED=n picks the world): no sky shows in a cave
$(call game,chunkcave,chunkcave,$(LKT_) hal/hal_chunk.c)
# build/farpic DIR: pictures of the far view and the made world's edge (hal/hal_farpic.c; to look at, not a check)
$(call game,farpic,chunk,$(LKT_) hal/hal_farpic.c)
# build/places [dir]: getting home (places, the arrow, the way back, beds)
$(call tool,places,t,$(LKT_) hal/hal_places.c)
# build/marker: where the guide's marker sits on the screen, and three wrong rules that must fail (hal/hal_marker.c)
$(call tool,marker,plain,hal/hal_marker.c games/lightkeep/marker.c)
# build/names [dir]: names (ideas, the letter entry completing words, a keyboard typing)
$(call tool,names,t,$(LKT_) hal/hal_names.c)
# build/spring [dir]: a picture of a spring after it has run (hal_spring.c)
$(call tool,spring,t,$(LKT_) hal/hal_spring.c)
# build/wonders [dir]: the wonders and their lights
$(call tool,wonders,t,$(LKT_) hal/hal_wonders.c)
# build/diary [out.bin]: the play diary; out.bin is its blob, for build/report
$(call tool,diary,t,$(LKT_) hal/hal_diary.c)
# build/trail [out.bin]: the trail (what a visit did, in order), for build/report --trail
$(call tool,trail,t,$(LKT_) hal/hal_trail.c)
# build/report [-h]: what the play diary says (saves/blob16.bin, or a file; --hex: the Pico's "blob 16" over USB)
$(call tool,report,plain,hal/hal_report.c hal/hal_report_trail.c games/lightkeep/items.c)
# build/alloc: the player's plan and the allocator, a walk-forward model against bands, then visits
$(call tool,alloc,t,$(LKT_) hal/hal_alloc.c)
# build/night [dir]: the night sky, travel by light, the music's scales, the welcome's LAST TIME line
$(call tool,night,t,$(LKT_) hal/hal_night.c)
# build/framecap [dir [scene...]]: one frozen frame split into passes (depth, kind, light, shadow, raw tile colour, dirty rects) read out of the
# real renderer by its LK_DEV capture hooks (render.c); make capture-lk OUT=dir writes PNG + meta.json (default build/capture), see hal/hal_capture.c
$(call tool,framecap,t,$(LKT_) hal/hal_capture.c)
# build/mockland DIR [scene...]: the land under the design mock screens (blank/mock/mock.py), LK_DEV picture tool, not a check
$(call tool,mockland,t,$(LKT_) hal/hal_mock.c)
# build/worldrec OUT.json [TICKS]: the window's and the far grid's growth during a scripted walk, read from the game's own state (hal/hal_worldrec.c)
$(call tool,worldrec,t,$(LKT_) hal/hal_worldrec.c)
# build/textures OUT.json: the grown tiles with their growth steps (grow.c stopped early under LK_DEV), for the explainer site
$(call tool,textures,t,$(LKT_) hal/hal_textures.c)
# build/clips SCENE OUT.raw [FRAMES]: raw frames of scripted real play for the explainer site's clips (hal/clips.sh runs ffmpeg)
$(call tool,clips,t,$(LKT_) hal/hal_clips.c)
# build/craft [dir]: the craft pass (milestone 6) against HISTORY.md's bands
$(call tool,craft,t,$(LKT_) hal/hal_craft.c)
# build/tiles [FILE.ppm [SEASON]]: every grown tile (grow.c) checked for what grew it (beds, moss in cracks, ripples,
# fissures, cured grass); with FILE, each drawn by look in a season
$(call tool,tiles,t,$(LKT_) hal/hal_tiles.c)
# build/meadow DIR: four top-down pictures of the ground round the spawn, to look at the grass over a wide area
$(call tool,meadow,t,$(LKT_) hal/hal_meadow.c)
# build/whole [dir]: one game (milestone 8): mood, feedback, creatures, water, presses, motion
$(call tool,whole,t,$(LKT_) hal/hal_whole.c)
# build/pets: the pets' bond (mobs.c)
$(call tool,pets,t,$(LKT_) hal/hal_pets.c)
# build/food: wild food (items.c wild_food_k): the stock settles in its band however hard the player forages
$(call tool,food,t,$(LKT_) hal/hal_food.c)
# build/hunger [dir]: the food signs (lightkeep.c food_signs, items.c leaf_apple): a hungry player sees where food is; apples drawn are the roll's odds
$(call tool,hunger,t,$(LKT_) hal/hal_hunger.c)
# build/fish: fish and fishing (fish.c): bites by spot, hour and cold, rises, sizes by depth, skill over chance, the fight, food
$(call tool,fish,t,$(LKT_) hal/hal_fish.c)
# build/otter [dir]: the otter (small.c otters, fish.c fish_stock, signs.c otter_sign): its place by the take, its hour, its flight, the bites round it, a landed fish, its signs
$(call tool,otter,t,$(LKT_) hal/hal_otter.c)
# build/lives: the album's life entries (album.c life_seen, its hooks in small.c fish.c signs.c): found near and in view, not behind, far or walled off; an old profile keeps its finds; the pictures
$(call tool,lives,t,$(LKT_) hal/hal_lives.c)
# build/dark [flags]: the dark (siege.c's dark_* rules): bands for every policy, or one line per policy for a question
$(call tool,dark,t,$(LKT_) hal/hal_dark.c)
# build/keeps: the hours layer (keeps.c)
$(call tool,keeps,t,$(LKT_) hal/hal_keep_play.c)
# build/marches: the forever layers (marches.c): works, the deal, claims, roads, charters, settling, the save
$(call tool,marches,t,$(LKT_) hal/hal_marches.c)
# build/climate [seeds] [out.ppm]: the climate (climate.c) against a real map: belts, altitude, rain shadow, trees, a zone's edge as a belt (-e: one desert rim, a block a character)
$(call tool,climate,p,$(LKT_) hal/hal_climate.c)
# build/body [dir]: your body's heat and wetness (body.c) against the real body's: the model, the year at the start, the game
$(call tool,body,t,$(LKT_) hal/hal_body.c)
# build/wild: the wild and the weather (mobs.c): animals under cover in rain, a storm's dark slows the sun's burn, a rainy night sends one more
$(call tool,wild,t,$(LKT_) hal/hal_wild.c)
# build/life: the living land (eco.c): live cells stay their climate's, rise and fall each year, lands differ, a hunted cell recovers, a left one fades back, a world loaded is its climate's
$(call tool,life,t,$(LKT_) hal/hal_life.c)

# build/kinds [sheet.ppm]: a wild one's looks from its genes (kinds.c): 8 texels a block, Bergmann, Allen, Gloger, its ground,
# the winter coat, a light belly, side eyes, a pet's patches, many looks; seven body plans from one skeleton by the land
# (each made somewhere, two grazers of a land never one plan); readable: any two plans' outlines 8+ texels apart, every
# one met nearest its own plan's, its steps too, no lone texel or hole. build/kinds sheet.ppm plans.ppm draws them
$(call tool,kinds,t,$(LKT_) hal/hal_kinds.c)
# build/hunt: the land's hunter (a fox, mobs.c): takes the young, not a grown hare in the open nor a big boar, rests when
# fed, keeps from you, comes only where its cell has hunters, and one you kill is one fewer there
$(call tool,hunt,t,$(LKT_) hal/hal_hunt.c)
# build/slots: the 8 mob slots go by need (mobs.c mob_slot, LIFE.md 4.1): the lowest need goes to cover first, never a guard, no mob taken in
# sight, and a night's Gloom still comes when every slot is a grazer's
$(call tool,slots,t,$(LKT_) hal/hal_slots.c)
# build/harm: harm from hunters (mobs.c hunter_mind, life.h, LIFE.md 12): only a hunter whose window (pack, hunger) holds 70 kg and who is bold;
# signs before every bite; light drives it off; 2-4 days after full moon 2-6x the nights round it (R8); a Gloom's night plus theirs is bounded
$(call tool,harm,t,$(LKT_) hal/hal_harm.c)
# build/loop: the Minecraft-only test (PLAN 17.5 3-4): a farming, storing player over 6 nights through the game's own spawn: rich meets hungry hunters by night 1-4, lean fewer,
# neither wins over 60%; light at the store, baseline (bands with --bands)
$(call tool,loop,t,$(LKT_) hal/hal_loop.c)

# build/dev: one night or camp in real survival, fast (./dev.sh run; games/lightkeep/dev.c). Not in the checks: a developer tool
$(call tool,dev,t,$(LKT_) hal/hal_dev.c)
# build/fauna: wild ones made by their land, no fixed species: masses by cold and openness, every plan and hunter's
# name somewhere, the small met more (heads), speed (Hirt), flight and blows, prey (Carbone), herds (Jarman) by mass
$(call tool,fauna,t,$(LKT_) hal/hal_fauna.c)
# build/flora: wild plants whose form comes from their place (reeds, ferns, grass, cushions, cacti, herbs): the rule by
# condition, every form in a world, density as the model has it, pictures that differ and follow the seasons, picking
$(call tool,flora,t,$(LKT_) hal/hal_flora.c)
# build/floor [dir]: the land's plants and fungi from its cells (climate.c, eco.c): mushrooms under the crowns by the
# fungus, autumn and rain, the wood's own kinds; a grazed cell's bare ground and fewer flowers; drawn and picked
$(call tool,floor,t,$(LKT_) hal/hal_floor.c)
# build/water: water by the weather and the moon (climate.c, world.c): rivers rise and fall with the rain, the tide, ice, springs
$(call tool,water,t,$(LKT_) hal/hal_water.c)
# build/air: the air (climate.c fog, render.c the view's fog): TFC's fog rule (a morning in ten, 4-12 o'clock, valleys, wet land), the view's fog nearer and whiter
$(call tool,air,t,$(LKT_) hal/hal_air.c)
# build/moon: moonlight (sky.c moon_light): a week of bright and of dark nights a month, a full moon's night a step lighter, Glooms out 30-80% of a new moon's, grazers out by a full moon
$(call tool,moon,t,$(LKT_) hal/hal_moon.c)
# build/bow: the rainbow (sky.c): it stands 45 s when the rain stops by a low sun, opposite the sun, high and wide; none at noon, from snow, while it rains
$(call tool,bow,t,$(LKT_) hal/hal_bow.c)
# build/eclipse: eclipses on their real dates (sky.c, Meeus): NASA's 2017-2027 found, the century's count; a total one's noon is night, an annular one a ring of fire, a lunar one's moon copper
$(call tool,eclipse,t,$(LKT_) hal/hal_eclipse.c)
# build/aurora: the northern lights (sky.c): a night in 4-2 at the auroral oval, rarer at its edge, never in the middle latitudes, by day or under cloud; green curtains poleward that shimmer
$(call tool,aurora,t,$(LKT_) hal/hal_aurora.c)
# build/trees [dir]: a wild tree's shape from the world (world.c tree_plan): alone or in a wood, its water, the tree line,
# the wind, gaps, giants; whole trees, the land holds them; dir: a sheet of every kind side on and views in the game
$(call tool,trees,t,$(LKT_) hal/hal_trees.c)
# build/plants: plants (climate.c cover_column, lightkeep.c bees): under a tree's crown the grass thins, no flowers or young trees; an old field left goes to young trees; flowers by a field give a tenth more wheat and bees over them by a warm day
$(call tool,plants,t,$(LKT_) hal/hal_plants.c)
# build/walk [seed]: a walk through four lands scored as a walker meets it (ALIVE.md): seen, heard, moving, kinds, own, dead
$(call tool,walk,t,$(LKT_) hal/hal_walk.c)
# build/seasons: the season a place shows (climate.c season_at): by its own warmth, the thermal seasons (SMHI), not the calendar; belts, hemispheres, order, no flicker, in play
$(call tool,seasons,t,$(LKT_) hal/hal_seasons.c)
# build/chain: the five long chains of WORLD.md section 6 end to end (drought to fire to grazers and owls back; rain to flood; winter ice; the moon; tired soil); fails if a link is missing
$(call tool,chain,t,$(LKT_) hal/hal_chain.c)
# build/soil: the earth (world.c soil food, frozen ground): a field tired by its harvests grows slower and gives less, rests bare or takes ash, pales as it tires; no hoe or seed in frozen ground
$(call tool,soil,t,$(LKT_) hal/hal_soil.c)
# build/storm: lightning and thunder (storm.c) against the real storm: thunder 3 s a kilometre late, a bolt only out of a cumulonimbus, the flash by distance, the tallest struck, the ground current, fire in a dry year against a downpour, sand fused
$(call tool,storm,t,$(LKT_) hal/hal_storm.c)
# build/sound [dir]: the soundtrack's loudness, key, DC, low end, aliasing, melodies, duck, echo, limiter
$(call tool,sound,t,$(LKT_) hal/hal_sound.c)
# build/sfxdump DIR: six UI sounds from audio.c as WAV (hal/sfx_dump.sh encodes them for the public page); not a check
$(call tool,sfxdump,p,$(LKT_) hal/hal_sfxdump.c)
# build/caves [seeds]: the caves as a player meets them
$(call tool,caves,p,$(LKT_) hal/hal_caves.c)
# build/gencost [seeds]: ns and hash4 calls a generated column (gen_column), on the Mac; the Pico's own count is ./prof.sh --update
$(call tool,gencost,p,$(LKT_) hal/hal_gencost.c)
# build/arrive [seeds]: a new world's window made small first and grown ring by ring ends as world_load's (hal/hal_arrive.c)
$(call tool,arrive,t,$(LKT_) hal/hal_arrive.c)
# build/light: the light is exact: after every change to it, the window's light made again from the sources must be the same
$(call tool,light,t,$(LKT_) hal/hal_light.c)
$(call tool,mine,p,$(LKT_) hal/hal_mine.c)
# build/balance [seeds] [-v] [--keeps|--works]: hundreds of seeds through world generation, against bands
$(call tool,balance,p,$(LKT_) hal/hal_balance.c hal/hal_keeps.c hal/hal_works.c)

# ---------- the album (ALBUM.md) ----------
# build/album [dir]: the soundtrack as 12 tracks at 44.1 kHz with its bands (default soundtrack/)
$(call tool,album,p,$(LKT_) hal/hal_album.c)
# build/cover out.ppm: the album's cover, drawn by the game's own renderer
$(call tool,cover,cover,$(LKT_) hal/hal_cover.c)

# ---------- the Pico host, without a board (PICO.md) ----------
# build/cores [frames] [seed]: the Pico's frame on two threads, exits 1 on a difference; --writes lists shared writes
$(call tool,$(HX)cores,cores,$(LKT_) hal/hal_cores.c)
# build/flash [rounds] [seed]: the board's save storage (core/flashstore.c) on a simulated NOR flash
$(call tool,$(HX)flash,plain,core/flashstore.c hal/hal_flash.c)
# build/eco [days] [seed] [knob=value] (make build/eco): the emergent-ecology model (ECOLOGY.md): cells of plant, litter, fungus,
# grazers and hunters with traits; persist, variety, fit to climate, two kinds, waves, recovery. Research, not in test-lk
$(call tool,eco,plain,hal/hal_eco.c)
# build/bodies [-v] (TABLE=games/lightkeep/eco_plans.h writes the table): the body plans each land's wild ones evolved
# (ALIVE.md step 7): trait histograms under selection, competition and migration from one ancestor; branching only when
# competition is narrower than the food, each plan where research puts it, each cause off takes its plan away
$(call tool,bodies,plain,hal/hal_bodies.c)
# the game's own tests on that storage instead of the RAM one (saves, albums, photos, journals): same pictures
$(call tool,$(HX)headless-lk-flash,tmf,$(LKT_) core/flashstore.c hal/hal_headless.c)
$(call tool,$(HX)shots-flash,tf,$(LKT_) core/flashstore.c hal/hal_shots.c)

# build/isomap -h: map pictures of a saved world, to share (reads ./saves, never writes)
$(call tool,isomap,map,$(LKT_) hal/hal_isomap.c,-lz)

BINS := hotelkeys hotelcrew hotelpair hotelnet hotelteam hotellook hotelflow hotelrun hotelmind hotelgen headless-kyan sdl-kyan dev sdl-lk-dev headless sdl headless-fp sdl-fp headless-lk headless-lk-night sdl-lk shots grid shell rush doors grave title gov gov-night chunk chunkcave places marker arrive \
        names wonders diary trail report alloc night craft whole pets food hunger fish otter lives dark keeps marches climate body wild life kinds hunt slots harm loop floor water air moon bow eclipse aurora plants trees seasons walk chain soil storm bodies fauna flora sound caves balance \
        album cover cores flash headless-lk-flash shots-flash isomap tiles framecap mockland worldrec textures clips
LK_CHECKS := hotelgen hotelmind hotelflow hotelkeys hotelrun hotelteam hotelcrew hotelnet hotelpair hotellook light headless-lk headless-lk-night caves shots grid shell rush doors grave title gov gov-night chunk chunkcave places marker arrive names balance wonders diary trail \
        report alloc night craft tiles sound whole pets food hunger fish otter lives dark keeps marches climate body wild life kinds hunt slots harm loop floor water air moon bow eclipse aurora plants trees seasons walk chain soil storm bodies fauna flora

all: headless

# make NAME builds build/NAME on every core (make 3.81 cannot turn on -j from inside a Makefile).
$(BINS):
	@$(MAKE) -s -j$(NPROC) $(B)/$@

# Browser build (brew install emscripten): make web-lk, then serve build-web/ (see WEB.md).
# gnu11 because EM_ASM needs it; saves persist in IndexedDB.
web-lk: $(CORE) $(LKG) hal/hal_sdl.c
	mkdir -p build-web
	emcc -O2 -std=gnu11 -DSDL_STICKS $(LKD) $(LKW) $(LK) $(INC) $^ -o build-web/index.html -sUSE_SDL=2 \
	  -sALLOW_MEMORY_GROWTH -sEXPORTED_RUNTIME_METHODS=FS -sEXPORTED_FUNCTIONS=_main,_lk_fs_ready -lidbfs.js

# Everything the Pico host rests on that can be tested without a board. The firmware itself:
#   export PICO_SDK_PATH=...; cmake -S pico -B build-pico && cmake --build build-pico   (see PICO.md)
test-pico:
	@$(MAKE) -s -j$(NPROC) $(B)/$(HX)cores $(B)/$(HX)flash $(B)/$(HX)headless-lk-flash $(B)/$(HX)shots-flash
	build/$(HX)flash
	set -o pipefail; build/$(HX)cores 3000 1 | tail -2
	set -o pipefail; build/$(HX)cores 3000 2 | tail -1
	set -o pipefail; build/$(HX)headless-lk-flash 3000 1 | head -1
	set -o pipefail; build/$(HX)shots-flash $(B)/out/$(HX)shots-flash | tail -1

# CPU estimate: same game built for the Pico 2's core (Cortex-M33), run under QEMU.
# brew install qemu arm-none-eabi-gcc     (see hal/hal_qemu.c for what is measured)
# Homebrew's arm-none-eabi-gcc has no libc; the Arm GNU toolchain in ~/.local/armgnu is used when it is there.
# Override: make ... ARMCC=/path/to/arm-none-eabi-gcc
ARMGNU  := $(firstword $(wildcard $(HOME)/.local/armgnu/*/bin/arm-none-eabi-gcc))
ARMCC   := $(if $(ARMGNU),$(ARMGNU),arm-none-eabi-gcc)
ARMFLAGS := -O2 -std=c11 -Wall -Wextra -mcpu=cortex-m33 -mthumb -mfloat-abi=hard -mfpu=fpv5-sp-d16 \
            -ffreestanding -fno-math-errno -fno-tree-loop-distribute-patterns -nostdlib -nostartfiles \
            -Ihal/qemu/include -T hal/qemu/link.ld
# An Arm image: each source is compiled to its own object (in parallel, through ccache), then linked in source order.
# $(1): extra flags. Use in a recipe whose prerequisites hold the sources; $@ is the image. Same flags as one gcc call
# over all the sources, so the image is the same bytes (checked: cmp against the one-call build).
# (-T is a link option; ccache takes the linker script for a second input file and gives up, so compiles go without it)
ARMCFLAGS := $(subst -T hal/qemu/link.ld,,$(ARMFLAGS))
ARMDEPS := $(wildcard include/*.h core/*.h hal/*.h hal/qemu/include/*.h games/lightkeep/*.h games/kyan/*.h)
ARMOBJ   = $(O)/arm/$(basename $(notdir $@))
ARMOBJS  = $(foreach s,$(filter %.c,$^),$(ARMOBJ)/$(subst /,_,$(s)).o)
define ARMIMAGE
@rm -rf $(ARMOBJ); mkdir -p $(ARMOBJ)
@printf '%s\n' $(filter %.c,$^) | xargs -n1 -P$(NPROC) sh -c '$(CCACHE) $(ARMCC) $(ARMCFLAGS) $(1) $(INC) -c $$1 -o $(ARMOBJ)/$$(echo $$1 | tr / _).o' _ || { rm -rf $(ARMOBJ); exit 1; }
$(ARMCC) $(ARMFLAGS) $(ARMOBJS) -o $@ -lm -lgcc
endef

# make armvar OUT=path.elf [ARMX='-g -DPP_PHOTOS ...'] [ARMLD=linker script] [GOV=]: the picoplay-auto image with extra flags, into OUT (prof.sh, scenes.sh: a flag variant
# of the model's image). ARMX reaches every compile (and so is part of the object's key): each flag set has its own object directory
# (build/obj/arm/fNNN, NNN = cksum of the flags; ccache makes a repeat free), so variants never share an object, and variants run side by side.
ARMVSRC := core/gfx.c $(LKG) hal/hal_picoplay.c
ARMVF   := $(GOV) -DLK_AUTOSTART=1 $(LKD) $(LK) $(ARMX)
sq       = '$(subst ','\'',$(1))'
ARMVDIR := $(O)/arm/f$(shell printf '%s' $(call sq,$(ARMVF)) | cksum | cut -d' ' -f1)
.PHONY: armvar
armvar: $(ARMVSRC) $(ARMDEPS)
	@test -n '$(OUT)' || { echo 'make armvar OUT=path.elf [ARMX=flags]'; exit 1; }
	@mkdir -p $(ARMVDIR) $(dir $(OUT))
	@printf '%s\n' $(ARMVSRC) | ARMVF_X=$(call sq,$(ARMVF)) xargs -n1 -P$(NPROC) sh -c 'o=$(ARMVDIR)/$$(echo $$1 | tr / _).o; eval "$(CCACHE) $(ARMCC) $(ARMCFLAGS) $$ARMVF_X $(INC) -c $$1 -o $$o.$$$$.tmp" && mv $$o.$$$$.tmp $$o' _ || { rm -f $(ARMVDIR)/*.tmp; exit 1; }
	@$(ARMCC) $(subst hal/qemu/link.ld,$(or $(ARMLD),hal/qemu/link.ld),$(ARMFLAGS)) $(foreach s,$(ARMVSRC),$(ARMVDIR)/$(subst /,_,$(s)).o) -o $(OUT).$$$$.tmp -lm -lgcc && mv $(OUT).$$$$.tmp $(OUT)

# make hostvar SRC=hal/hal_x.c OUT=path DVF='-DLK_FAR=0 ...': a developer-build tool (V_t) with extra compile flags, objects in a directory keyed by the flags
# (build/obj/host/fNNN; ccache makes a repeat free), for measuring one knob at several settings (hal/distance.sh).
DVSRC   := $(CORE) $(LKG) $(SRC)
DVF2    := $(V_t) $(DVF)
DVDIR   := $(O)/host/f$(shell printf '%s' $(call sq,$(DVF2)) | cksum | cut -d' ' -f1)
.PHONY: hostvar
hostvar: $(DVSRC)
	@test -n '$(OUT)' -a -n '$(SRC)' || { echo "make hostvar SRC=hal/hal_x.c OUT=path [DVF=flags]"; exit 1; }
	@mkdir -p $(DVDIR) $(dir $(OUT))
	@printf '%s\n' $(DVSRC) | DVF_X=$(call sq,$(DVF2)) xargs -n1 -P$(NPROC) sh -c 'o=$(DVDIR)/$$(echo $$1 | tr / _).o; eval "$(CCACHE) $(CC) $(CFLAGS) $$DVF_X $(INC) -c $$1 -o $$o.$$$$.tmp" && mv $$o.$$$$.tmp $$o' _ || { rm -f $(DVDIR)/*.tmp; exit 1; }
	@$(CC) $(foreach s,$(DVSRC),$(DVDIR)/$(subst /,_,$(s)).o) -o $(OUT).$$$$.tmp -lm && mv $(OUT).$$$$.tmp $(OUT)

QEMU    := qemu-system-arm -M mps2-an505 -display none -monitor none -serial none \
           -semihosting-config enable=on,target=native -icount shift=0 -kernel

$(B)/qemu-fp.elf: core/gfx.c $(FPG) hal/hal_qemu.c
	$(ARMCC) $(ARMFLAGS) $(FP) $(INC) $^ -o $@ -lgcc

# Starts straight in a survival world (no title screen) so gameplay frames are measured.
$(B)/$(HX)qemu-lk.elf: core/gfx.c $(LKG) hal/hal_qemu.c $(ARMDEPS)
	$(call ARMIMAGE,-DLK_AUTOSTART=1 $(LKD) $(LK))

# The cost of flowing water alone, during a flood (see water_bench in hal/hal_qemu.c).
$(B)/$(HX)qemu-lk-water.elf: core/gfx.c $(LKG) hal/hal_qemu.c $(ARMDEPS)
	$(call ARMIMAGE,-DLK_AUTOSTART=1 -DLK_WATER_BENCH $(LKD) $(LK))

# KYAN on the Pico 2 model: make cpu-kyan (instructions per frame, random buttons: hal_qemu.c) and make pico-play-kyan (a window at the Pico's speed).
$(B)/qemu-kyan.elf: core/gfx.c $(KYG) hal/hal_qemu.c $(ARMDEPS)
	$(call ARMIMAGE,$(LKD) $(LK))
$(B)/picoplay-kyan.elf: core/gfx.c $(KYG) hal/hal_picoplay.c hal/picoplay.h $(ARMDEPS)
	$(call ARMIMAGE,$(GOV) $(LKD) $(LK))
# (hal/qcache.sh: the answer is kept under the hash of the .elf and the command, so an unchanged build costs 0 s; NOCACHE=1 reruns; killed after 300 s)
cpu-kyan: $(B)/qemu-kyan.elf
	@hal/qcache.sh -n cpu-kyan -k $< -t 300 -- $(QEMU) $<
# make check-kyan: the scripted match twice (3000 frames): no crash, dirty rects == full render, the same state hashes (frames 1000, 2000, 3000) both times
check-kyan: $(B)/headless-kyan
	@a=$$($(B)/headless-kyan 3000 1 | sed -n 1,7p) && b=$$($(B)/headless-kyan 3000 1 | sed -n 1,7p) && [ "$$a" = "$$b" ] && echo "$$a" | grep -q 'PASS: dirty' && echo "kyan: PASS (same state hashes twice: $$(echo "$$a" | sed -n 1,3p | sed 's/state hash at //' | tr '\n' ' '))" || { echo "kyan: FAIL"; exit 1; }

# make check-kyan-loop: the whole game loop in RAM slots: boot, title, map, three places, the save, a reboot that loads it, the same state (a damaged save refused); pictures: build/headless-kyan --loop DIR
check-kyan-loop: $(B)/headless-kyan
	@$(B)/headless-kyan --loop | tail -1 | grep -q PASS && echo "kyan-loop: PASS ($$($(B)/headless-kyan --loop | sed -n 1p | cut -c1-120))" || { $(B)/headless-kyan --loop; echo "kyan-loop: FAIL"; exit 1; }

# make check-kyan-ladder: one fixed scripted player (hal/hal_kyan_ladder.c) plays 100 seeds against each of the 5 levels; one line, its win share per level.
# Bands (hal/hal_kyan_ladder.c header): each level >= 0.05 below the last, SLOW >= 0.70, HARD <= 0.50; exit 1 if one fails. Not part of test-lk (it reports numbers).
$(B)/kyan-ladder: hal/hal_kyan_ladder.c games/kyan/kcount.c games/kyan/kcount.h games/kyan/match.c games/kyan/match.h games/kyan/ladder_data.h
	cc -O2 -std=c11 -Wall -Wextra -ffp-contract=off -Iinclude -Icore -Ihal -o $@ hal/hal_kyan_ladder.c games/kyan/kcount.c games/kyan/match.c -lm
check-kyan-ladder: $(B)/kyan-ladder
	@$(B)/kyan-ladder

# make check-kyan-places: the places of KYAN (games/kyan/places.c): hold on a win, fall on a loss, the save bytes, the settle between matches (hal/hal_kyan_places.c). One line; exit 1 on FAIL. Not part of test-lk.
$(B)/kyan-places: hal/hal_kyan_places.c games/kyan/places.c games/kyan/places.h games/kyan/held.c games/kyan/held.h games/kyan/notebook.c games/kyan/notebook.h games/kyan/season.c games/kyan/pressure.c games/kyan/kcount.c games/kyan/kcount.h games/kyan/match.c games/kyan/match.h games/kyan/ladder_data.h
	cc -O2 -std=c11 -Wall -Wextra -ffp-contract=off -Iinclude -Icore -Ihal -o $@ hal/hal_kyan_places.c games/kyan/places.c games/kyan/held.c games/kyan/notebook.c games/kyan/season.c games/kyan/pressure.c games/kyan/kcount.c games/kyan/match.c -lm
check-kyan-places: $(B)/kyan-places
	@$(B)/kyan-places
# make check-kyan-notebook check-kyan-places (PLAN P7): 20 boards, 3 watched matches fill the notebook; a plan from it vs random cells vs nothing over 40 matches each (measure in hal/hal_kyan_notebook.c). One line; exit 1 on FAIL. Not part of test-lk.
$(B)/kyan-notebook: hal/hal_kyan_notebook.c games/kyan/kcount.c games/kyan/kcount.h games/kyan/notebook.c games/kyan/notebook.h games/kyan/match.c games/kyan/match.h games/kyan/ladder_data.h
	cc -O2 -std=c11 -Wall -Wextra -ffp-contract=off -Iinclude -Icore -Ihal -o $@ hal/hal_kyan_notebook.c games/kyan/kcount.c games/kyan/notebook.c games/kyan/match.c -lm
check-kyan-notebook: $(B)/kyan-notebook
	@$(B)/kyan-notebook

# make check-kyan-arc (PLAN P8): 200 simulated days (fast, slow, idle styles) on the real match: new-problem gaps, held-place loss rate, win share by quarter (definition and bands in hal/hal_kyan_arc.c; per-day log build/log/arc.log). One line; exit 1 on FAIL. Not part of test-lk.
$(B)/kyan-arc: hal/hal_kyan_arc.c games/kyan/kcount.c games/kyan/kcount.h games/kyan/notebook.c games/kyan/held.c games/kyan/season.c games/kyan/pressure.c games/kyan/match.c games/kyan/match.h games/kyan/held.h games/kyan/notebook.h games/kyan/ladder_data.h
	cc -O2 -std=c11 -Wall -Wextra -ffp-contract=off -Iinclude -Icore -Ihal -o $@ hal/hal_kyan_arc.c games/kyan/kcount.c games/kyan/notebook.c games/kyan/held.c games/kyan/season.c games/kyan/pressure.c games/kyan/match.c -lm
check-kyan-arc: $(B)/kyan-arc
	@mkdir -p build/log && $(B)/kyan-arc

# make check-kyan-board (PLAN P2): the strong player at FAIR on 40 boards x 10 seeds; stdev of the win share across boards (band in hal/hal_kyan_board.c). Not part of test-lk.
$(B)/kyan-board: hal/hal_kyan_board.c games/kyan/kcount.c games/kyan/kcount.h games/kyan/match.c games/kyan/match.h games/kyan/ladder_data.h
	cc -O2 -std=c11 -Wall -Wextra -ffp-contract=off -Iinclude -Icore -Ihal -o $@ hal/hal_kyan_board.c games/kyan/kcount.c games/kyan/match.c -lm
check-kyan-board: $(B)/kyan-board
	@$(B)/kyan-board

# make check-kyan-pressure (PLAN P5): the strong player at footprints 0..40 with pressure_of(F); monotone, heals, level steps <= 1 (band in hal/hal_kyan_pressure.c). Not part of test-lk.
$(B)/kyan-pressure: hal/hal_kyan_pressure.c games/kyan/kcount.c games/kyan/kcount.h games/kyan/pressure.c games/kyan/pressure.h games/kyan/match.c games/kyan/match.h games/kyan/ladder_data.h
	cc -O2 -std=c11 -Wall -Wextra -ffp-contract=off -Iinclude -Icore -Ihal -o $@ hal/hal_kyan_pressure.c games/kyan/kcount.c games/kyan/pressure.c games/kyan/match.c -lm
check-kyan-pressure: $(B)/kyan-pressure
	@$(B)/kyan-pressure

# make check-kyan-coop: two matches joined by a bad simulated cable (hal/hal_kyan_coop.c): same hashes as one device, no desync, short stalls; a dead line goes solo. One line.
$(B)/kyan-coop: hal/hal_kyan_coop.c games/kyan/kcount.c games/kyan/kcount.h games/kyan/coop.c games/kyan/coop.h games/kyan/match.c games/kyan/match.h
	cc -O2 -std=c11 -Wall -Wextra -ffp-contract=off -Iinclude -Icore -Ihal -o $@ hal/hal_kyan_coop.c games/kyan/kcount.c games/kyan/coop.c games/kyan/match.c -lm
# make check-kyan-pair: two real games (hal/hal_kyancoop.c) over a TCP socket on this computer: 3000 frames, same hashes on both and as one solo match fed both inputs; a touched state is caught (OUT OF SYNC); a leaving player gives LINK LOST. One line. `build/kyan-pair shots=DIR` writes the co-op screens.
check-kyan-pair: $(B)/kyan-pair
	@$(B)/kyan-pair | tail -1
check-kyan-coop: $(B)/kyan-coop
	@$(B)/kyan-coop

# make check-kyan-season: the food chain between matches (games/kyan/season.c, hal/hal_kyan_season.c): herd follows grass (Pearson >= 0.6), no collapse or blow-up in 20 seasons, soil recovers. One line; exit 1 on a failure.
$(B)/kyan-season: hal/hal_kyan_season.c games/kyan/kcount.c games/kyan/kcount.h games/kyan/season.c games/kyan/season.h
	cc -O2 -std=c11 -Wall -Wextra -ffp-contract=off -o $@ hal/hal_kyan_season.c games/kyan/season.c games/kyan/kcount.c
check-kyan-season: $(B)/kyan-season
	@$(B)/kyan-season

# make check-kyan-held: a held place settled without you (games/kyan/held.c, hal/hal_kyan_held.c): same-seed settle == played (bit-exact), new-seed hold rate within 0.25 of fresh play, an empty plan does worse. One line; exit 1 on a failure.
$(B)/kyan-held: hal/hal_kyan_held.c games/kyan/kcount.c games/kyan/kcount.h games/kyan/held.c games/kyan/held.h games/kyan/match.c games/kyan/match.h games/kyan/ladder_data.h
	cc -O2 -std=c11 -Wall -Wextra -ffp-contract=off -Iinclude -Icore -Ihal -o $@ hal/hal_kyan_held.c games/kyan/kcount.c games/kyan/held.c games/kyan/match.c -lm
check-kyan-held: $(B)/kyan-held
	@$(B)/kyan-held

# make check-kyan-mistake (PLAN P3): the mistake line (games/kyan/mistake.c, hal/hal_kyan_mistake.c): a harmful place planted in 20 won matches is named; unplanted matches raise few false alarms. One line; exit 1 on a failure. Not part of test-lk.
$(B)/kyan-mistake: hal/hal_kyan_mistake.c games/kyan/mistake.c games/kyan/mistake.h games/kyan/kcount.c games/kyan/kcount.h games/kyan/held.c games/kyan/held.h games/kyan/match.c games/kyan/match.h games/kyan/ladder_data.h
	cc -O2 -std=c11 -Wall -Wextra -ffp-contract=off -Iinclude -Icore -Ihal -o $@ hal/hal_kyan_mistake.c games/kyan/mistake.c games/kyan/kcount.c games/kyan/held.c games/kyan/match.c -lm
check-kyan-mistake: $(B)/kyan-mistake
	@$(B)/kyan-mistake

# make report-kyan (PLAN P9): how KYAN is played, ONE line name=count for every counter (games/kyan/kcount.h): the arc campaign (3 styles x 3 reps x 200 days)
# plus the co-op line test, counters added. Exit 1 if a MUST-FIRE counter is zero. Log: build/log/report-kyan.log.
KY_MUST := won0 lost0 push place_post place_launch season_step pressure_step pressure_up held_won held_lost nb_plan
report-kyan: $(B)/kyan-arc $(B)/kyan-coop
	@mkdir -p build/log && { $(B)/kyan-arc report; $(B)/kyan-coop report; } | awk -v must="$(KY_MUST)" 'BEGIN { nm = split(must, M, " ") } \
	  { for (i = 1; i <= NF; i++) { split($$i, kv, "="); if (!(kv[1] in v)) { o[++n] = kv[1] } v[kv[1]] += kv[2] } } \
	  END { bad = ""; for (i = 1; i <= n; i++) printf("%s=%d%s", o[i], v[o[i]], (i < n) ? " " : "\n"); \
	        for (i = 1; i <= nm; i++) if (v[M[i]] == 0) bad = bad " " M[i]; \
	        if (bad != "") print "report-kyan: FAIL, never fired:" bad }' > $(B)/log/report-kyan.log; \
	  cat $(B)/log/report-kyan.log; ! grep -q FAIL $(B)/log/report-kyan.log

# make test-kyan: every KYAN check, one after the other (the longest first would not help: they are short); one line each, stops at the first failure.
test-kyan:
	@set -e; for t in check-kyan check-kyan-loop check-kyan-ladder check-kyan-board check-kyan-season check-kyan-pressure check-kyan-held check-kyan-notebook check-kyan-places check-kyan-arc check-kyan-coop check-kyan-pair report-kyan; do $(MAKE) --no-print-directory $$t | cut -c1-600; done; echo "test-kyan: PASS"

# make scenes-kyan: a scripted match on the Pico 2 model (picks, places, cursor moves): frames over 33.3 ms, one line (exit 1 over 5 %)
scenes-kyan: $(B)/picoplay-kyan.elf $(B)/pico-play
	@hal/qcache.sh -n scenes-kyan -k $< -k $(B)/pico-play -f $(B)/log/scenes-kyan.csv -q -- $(B)/pico-play --headless --frames 1500 --keys '30:RIGHT,60:RIGHT,90:A,110:A,120:R,150:DOWN,180:A,210:R,240:A,300:R,330:A,400:R,420:RIGHT,450:A,600:L,620:A,900:R,910:A,1000:DOWN,1020:A' --elf $< --log /dev/null --csv $(B)/log/scenes-kyan.csv --skip 60 || { echo "scenes-kyan: FAIL (the run did not finish)"; exit 1; }; \
	awk 'NR>60 { t++; if ($$7 > 33.4) o++; if ($$7 > m) m = $$7 } END { printf "kyan %d/%d frames over 33.3 ms, max %.1f ms\n", o, t, m; exit (o * 20 > t) }' $(B)/log/scenes-kyan.csv
# make pico-kyan: both Pico-model checks at once (two cores: the two builds, then the two runs side by side)
pico-kyan:
	@$(MAKE) --no-print-directory -j2 scenes-kyan cpu-kyan
pico-play-kyan: $(B)/picoplay-kyan.elf $(B)/pico-play
	$(B)/pico-play --elf $(B)/picoplay-kyan.elf $(PICO_ARGS)

$(B)/qemu-iso.elf: core/gfx.c $(ISO) hal/hal_qemu.c
	$(ARMCC) $(ARMFLAGS) $(INC) $^ -o $@ -lgcc

# make pico-play: play LIGHTKEEP on the Mac with the real Pico 2 binary (Cortex-M33 code under QEMU), shown in a
# window at the speed the Pico 2 would run it (hal/picoplay_view.c; PICO.md, "Play at the Pico's speed").
# picoplay-auto.elf starts straight in a world (as qemu-lk.elf does), for the check against cpu-lk.
$(B)/$(HX)picoplay.elf: core/gfx.c $(LKG) hal/hal_picoplay.c hal/picoplay.h $(ARMDEPS)
	$(call ARMIMAGE,$(GOV) $(LKD) $(LK))

# make pico-play PHOTOS=1: real blob storage for the first save slot's photos (hal_picoplay.c PP_PHOTOS; the plain build's blobs are 1 KB, so no
# small picture fits and the photo grid shows none) and SMALLS=16 small pictures, so the album can be tried at the Pico's speed (ram: 79 KB more, and 240 KB for the shells, hal_picoplay.c PP_SHB_CAP; the model has 2 MB).
$(B)/$(HX)picoplay-photos.elf: core/gfx.c $(LKG) hal/hal_picoplay.c hal/picoplay.h $(ARMDEPS)
	$(call ARMIMAGE,$(GOV) -DPP_PHOTOS -DSMALLS=16 $(LKD) $(LK))

# make pico-play-dev: the same window with the developer tooling (games/lightkeep/dev.h): LK_DEV_* variables of the window's environment
# reach the guest through a file (PP_DEV_ENV), F3 toggles the readout, the new-world screen has the creative row.
$(B)/$(HX)picoplay-dev.elf: core/gfx.c $(LKG) hal/hal_picoplay.c hal/picoplay.h $(ARMDEPS)
	$(call ARMIMAGE,$(GOV) -DPP_PHOTOS -DSMALLS=16 -DLK_DEV -DLK_DEV_MENU -DPP_DEV_ENV $(LKD) $(LK))

# The album at the Pico's speed from the first frame (scripted with --keys): a numbered slot's world, real photo blobs (by hand: build/pico-play --headless --keys "100:UP,140:R,145:R,150:R,1100:START,..." --elf build/picoplay-albumauto.elf).
$(B)/$(HX)picoplay-albumauto.elf: core/gfx.c $(LKG) hal/hal_picoplay.c hal/picoplay.h $(ARMDEPS)
	$(call ARMIMAGE,$(GOV) -DLK_AUTOSTART=1 -DLK_AUTO_MODE=MODE_SURVIVAL -DLK_AUTO_SLOT=1 -DPP_PHOTOS -DSMALLS=16 $(LKD) $(LK))

$(B)/$(HX)picoplay-auto.elf: core/gfx.c $(LKG) hal/hal_picoplay.c hal/picoplay.h $(ARMDEPS)
	$(call ARMIMAGE,$(GOV) -DLK_AUTOSTART=1 $(LKD) $(LK))

$(B)/pico-play: hal/picoplay_view.c hal/picoplay.h
	$(CC) $(CFLAGS) -DCPU_MHZ=$(BOARD_MHZ) $(INC) $(SDLC) $< -o $@ $(SDLL)

# make pico-play PICO_ARGS=--native (PHOTOS=1 for the album, below): the window at the Pico's original 320x240 (any picoplay_view.c option works).
# The window build has real photo storage by default (PLAIN=1: the 1 KB-blob build the scenes use).
PPELF = $(if $(PLAIN),$(B)/$(HX)picoplay.elf,$(B)/$(HX)picoplay-photos.elf)
# make hotel: play HOTEL in the window (same as make sdl-lk HOTEL=1, then runs it); make hotel-pico: HOTEL on the Pico model (make pico-play HOTEL=1).
# Both write build/sdl-lk and the pico images of the HOTEL flavour, so run make sdl-lk (no flag) to get LIGHTKEEP's back.
.PHONY: hotel hotel-pico
hotel:
	$(MAKE) HOTEL=1 sdl-lk
	$(B)/sdl-lk
hotel-pico:
	$(MAKE) HOTEL=1 pico-play

pico-play: $(PPELF) $(B)/pico-play
	$(B)/pico-play --elf $(PPELF) $(PICO_ARGS)

# make pico-play-dev (LK_DEV_NIGHT=3 LK_DEV_FOOD=rich LK_DEV_START=1 make pico-play-dev, or ./dev.sh play --pico --night 3 --food rich).
pico-play-dev: $(B)/$(HX)picoplay-dev.elf $(B)/pico-play
	$(B)/pico-play --elf $(B)/$(HX)picoplay-dev.elf $(PICO_ARGS)

# make pico-play-native: the same window at the Pico's original 320x240 (= pico-play PICO_ARGS=--native).
pico-play-native: $(PPELF) $(B)/pico-play
	$(B)/pico-play --elf $(PPELF) --native

cpu-fp: $(B)/qemu-fp.elf
	$(QEMU) $<

cpu-lk: $(B)/$(HX)qemu-lk.elf
	$(QEMU) $<

# Real play on the Pico 2 model (pico-play, headless): walk+turn, fly+turn, diagonal flight; at most 5 % of each one's frames over 33.3 ms.
# ./scenes.sh (no --check) also runs the plain walk and flight and the cave rooms of seeds 2 and 4. Needs qemu and the Arm toolchain, like cpu-lk.
scenes-lk:
	./scenes.sh --check

# The same build on arcsim-gem5's Pico 2 model (flash cache, banked SRAM, M33 timing): cycles, not
# instructions. GEM5=<gem5 build dir>/gem5.opt GEM5CFG=<arcsim-gem5>/configs/example/rp2350/run.py
GEM5FRAMES ?= 600
GEM5SEED ?= 1
$(B)/$(HX)gem5-lk.elf: core/gfx.c $(LKG) hal/hal_qemu.c hal/qemu/link_pico.ld
	$(ARMCC) $(subst hal/qemu/link.ld,hal/qemu/link_pico.ld,$(ARMFLAGS)) -DLK_AUTOSTART=1 -DLK_GEM5=1 -DFRAMES=$(GEM5FRAMES) -DSEED=$(GEM5SEED) -DSVC_MEM_CAP=3840 $(LKD) $(LK) $(INC) core/gfx.c $(LKG) hal/hal_qemu.c -o $@ -lm -lgcc

cpu-lk-gem5: $(B)/$(HX)gem5-lk.elf
	$(GEM5) $(GEM5CFG) --core arm-m4-proxy --model accurate --firmware $<

cpu-lk-water: $(B)/$(HX)qemu-lk-water.elf
	$(QEMU) $<

cpu: $(B)/qemu-iso.elf
	$(QEMU) $<

test: headless
	build/headless 3000 1
	build/headless 3000 2 > /dev/null && echo "seed 2 ok"
	build/headless 3000 3 > /dev/null && echo "seed 3 ok"

test-fp: headless-fp
	build/headless-fp 3000 1
	build/headless-fp 3000 2 > /dev/null && echo "seed 2 ok"
	build/headless-fp 3000 3 > /dev/null && echo "seed 3 ok"

# Every LIGHTKEEP check, built on all cores, then run in parallel by checks.sh (one line each; logs in build/log/).
build-lk:
	@$(MAKE) -s -j$(NPROC) $(addprefix $(B)/,$(LK_CHECKS))

test-lk: build-lk
	@./checks.sh && $(MAKE) --no-print-directory test-kyan

# make capture-lk [OUT=dir]: the frame-capture passes of the scenes as PNG (hal/capture_png.py), for the explainer site
capture-lk: $(B)/framecap
	@rm -rf $(or $(OUT),build/capture) && $(B)/framecap $(or $(OUT),build/capture) && python3 -I hal/capture_png.py $(or $(OUT),build/capture)

clean:
	rm -rf build build.noindex frame.ppm

# The ARM builds take their flags from the command line, so they always rebuild.
.PHONY: test-kyan report-kyan check-kyan check-kyan-pair check-kyan-loop check-kyan-mistake check-kyan-pressure check-kyan-held check-kyan-coop check-kyan-season check-kyan-ladder check-kyan-board check-kyan-notebook check-kyan-arc cpu-kyan scenes-kyan pico-play-kyan capture-lk all build-lk pico-play pico-play-dev $(BINS) web-lk test test-fp test-lk test-pico clean cpu cpu-fp cpu-lk scenes-lk cpu-lk-water \
        $(B)/qemu-fp.elf $(B)/qemu-lk.elf $(B)/qemu-lk-water.elf $(B)/qemu-iso.elf
.PHONY: capture-lk all build-lk pico-play pico-play-dev $(BINS) web-lk test test-fp test-lk test-pico clean cpu cpu-fp cpu-lk scenes-lk cpu-lk-water \
        $(B)/qemu-fp.elf $(B)/$(HX)qemu-lk.elf $(B)/$(HX)qemu-lk-water.elf $(B)/qemu-iso.elf
