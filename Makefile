# LIGHTKEEP: a block-world game for the Raspberry Pi Pico 2 (320x240), simulated on the Mac.
# This repo holds the game (src/), its checks (checks/hal_*.c, one driver each) and its docs; the platform
# (include/, core/, the hosts in hal/, pico/, the shared rules console.mk) is the console-core repo.
# Run make from this folder; every binary goes to build/.

# Where the console is: a repo sits at games/console/NAME, a lane at games/console/.lanes/NAME/LANE.
CONSOLE ?= $(abspath $(or $(wildcard ../console-core),$(wildcard ../../../console-core),$(wildcard ../../../../console-core),$(error console-core not found: make CONSOLE=<path of console-core>)))
GAMEINC := -Isrc
# Block-world game knobs, e.g.  make sdl-lk LK="-DLK_VIEW_W=240 -DLK_VIEW_H=160"
LK      ?=
FINGER_X := $(LK)
include $(CONSOLE)/console.mk
# The Arm builds carry the board's looser float math (pico/CMakeLists.txt), so the model measures what the board runs.
ARMFLAGS += -ffast-math
ARMCFLAGS += -ffast-math
.DEFAULT_GOAL := all

LKG     := $(wildcard src/*.c)
# LIGHTKEEP draws in strips: no framebuffer (the LCD keeps the picture), see GAME_STRIPS in include/game.h
LKD     := -DGAME_STRIPS
# the window's (and the web page's) title: the game's name, as GAME_TITLE in src/lightkeep.h
LKW     := -DWINDOW_TITLE='"LIGHTKEEP"'
# test builds: every save is read back and compared with the edit table
LKT     := -DSAVE_VERIFY

# The variants: a name and its flags.
V_plain :=
# (LK_DEV: the developer capabilities, creative worlds; the checks start them. Not LK_DEV_MENU: build/title and
# build/shots still look at the shipping new-world screen)
# The checks' world surgery (a pond dug over 30 x 30 columns) makes up to 16,000 changes at once: their table is the old 16,384.
# The shipping table is 4,096 (the rest of a world is in flash, PLAN 19.9 12b): ts and tf are the builds that test it.
V_tb    := -DLK_DEV $(LKD) $(LKT) $(LK)
V_t     := -DLK_EDIT_CAP=16384 $(V_tb)
V_ts    := -DLK_EDIT_CAP=4096 -DSVC_REG_POOL=16384 $(V_tb)
V_tg    := -DLK_EDIT_CAP=4096 $(V_tb)
# the test build also taps START / SELECT now and then, so menus are exercised
V_tm    := -DTEST_MENU_BUTTONS $(V_tg)
# same, with 40-second days starting at dusk: nights, monsters and torches get tested
V_tn    := -DTEST_MENU_BUTTONS -DLK_DAY_LEN=1200 -DLK_START_TOD=650 $(V_tg)
V_p     := $(LKD) $(LK)
V_cover := -DLK_EDIT_CAP=65000 -DWIN=176 -DLK_MAX_DIST=64 $(LKD) $(LK)
V_cores := -DTEST_MENU_BUTTONS -DGAME_CORES=2 -DLK_JOB_TRAP $(V_t)
# the frame governor on, in a world at once (build/gov); and at dusk (build/gov-night: prof.sh's night)
V_gov   = $(GOV) -DLK_AUTOSTART=1 $(V_tg)
V_chunk = -DLK_PROBE -DLK_GOV_FIX=0 -DLK_AUTO_MODE=MODE_CREATIVE $(V_gov)
V_chunkcave = -DLK_PROBE -DLK_GOV_FIX=0 -DLK_AUTO_MODE=MODE_SURVIVAL -DLK_AUTO_CAVE -include checks/chunk_seed.h -DLK_AUTO_SEED=lk_chunk_seed $(V_gov)
V_govn  = -DLK_START_TOD='(LK_DAY_LEN*17/20)' $(V_gov)
V_tmf   := -DTEST_MENU_BUTTONS -DSVC_FLASHSIM $(V_t)
V_tf    := -DSVC_FLASHSIM $(V_ts)
# the measuring build (src/measure.c) on the Mac: build/measure
V_meas  := -DLK_MEASURE $(V_tf)
# keyboard + mouse mapped onto the two sticks (SDL_STICKS), plus any gamepad
V_lksdl := -DSDL_STICKS $(LKD) $(LKW) $(LK) $(SDLC)
# make sdl-lk DEV=1: the window game with creative (own objects; the shipping ones stay)
V_lksdldev := -DLK_DEV -DLK_DEV_MENU $(V_lksdl)
# one ray per pixel and a 176-column window: map pieces up to 160 blocks across
V_map   := -DLK_SCALE=1 -DLK_ADAPT=1 -DWIN=176
# two players (src/coop.c): in the Mac game; build/coop-check starts straight into a world
V_lkplay := -DLK_COOP $(V_lksdl)
V_lkcoop := -DLK_COOP -DLK_AUTOSTART=1 -DLK_AUTO_MODE=MODE_SURVIVAL -DLK_AUTO_SEED=42 $(V_lksdl)
V_lkcoopd := $(V_lkcoop) -DLK_DEV
VARIANTS := lkcoop lkcoopd lkplay plain t ts tg tm tn p cover cores gov govn chunk chunkcave tmf tf meas lksdl lksdldev map
$(call variants,$(VARIANTS))
LKT_ = $(CORE) $(LKG)

# ---------- the games (Mac window: brew install sdl2) ----------
$(call game,headless-lk,tm,$(LKT_) $(CP)hal/hal_headless.c)
$(call game,headless-lk-night,tn,$(LKT_) $(CP)hal/hal_headless.c)
ifeq ($(DEV),1)
$(call game,sdl-lk,lksdldev,$(LKT_) $(CP)hal/hal_sdl.c,$(SDLL))
else
$(call game,sdl-lk,lkplay,$(LKT_) $(CP)hal/hal_sdl.c $(CP)hal/svc_net_bsd.c,$(SDLL))
endif
# build/coop-check: two processes of it see each other and share a block (not in checks.list: it uses the network)
$(call tool,coop-check,lkcoop,$(LKT_) checks/hal_coop.c $(CP)hal/svc_net_bsd.c)
# build/relay: the meeting point for players on different networks (tools/relay.c)
build/relay: tools/relay.c | build
	$(CC) -O2 -Wall -Wextra -o $@ $<
# build/sdl-lk-dev: the same window game with the developer tooling, beside the shipping build/sdl-lk (./dev.sh play)
$(call game,sdl-lk-dev,lksdldev,$(LKT_) $(CP)hal/hal_sdl.c,$(SDLL))

# ---------- LIGHTKEEP's checks, each through the real input path; each exits 1 on a failure ----------
# build/shots [dir]: PPM screenshots of a scripted session (every screen)
$(call tool,shots,t,$(LKT_) checks/hal_shots.c)
# build/doors, build/grave: door and grave rules
$(call tool,doors,ts,$(LKT_) checks/hal_doors.c)
$(call tool,grave,ts,$(LKT_) checks/hal_grave.c)
# build/title [dir]: the picture behind the title menus
$(call tool,title,t,$(LKT_) checks/hal_title.c)
# build/gov SCENE: the frame governor holds the budget and does not flicker (checks/hal_gov.c)
$(call game,gov,gov,$(LKT_) checks/hal_gov.c)
$(call game,gov-night,govn,$(LKT_) checks/hal_gov.c)
# build/chunk SCENE [frames] [dir]: a walk or flight never shows a column inside the view that is not made yet (checks/hal_chunk.c)
$(call game,chunk,chunk,$(LKT_) checks/hal_chunk.c)
# build/chunkcave SCENE: the same walk in survival, starting in a cave room (CHUNK_SEED=n picks the world): no sky shows in a cave
$(call game,chunkcave,chunkcave,$(LKT_) checks/hal_chunk.c)
# build/farpic DIR: pictures of the far view and the made world's edge (checks/hal_farpic.c; to look at, not a check)
$(call game,farpic,chunk,$(LKT_) checks/hal_farpic.c)
# build/flicker --dump/--cmp: does the outer band's soft edge shimmer in a slow turn (checks/hal_flicker.c; build twice, see its header)
$(call game,flicker,chunk,$(LKT_) checks/hal_flicker.c)
# build/places [dir]: getting home (places, the arrow, the way back, beds)
$(call tool,places,t,$(LKT_) checks/hal_places.c)
# build/marker: where the guide's marker sits on the screen, and three wrong rules that must fail (checks/hal_marker.c)
$(call tool,marker,plain,checks/hal_marker.c src/marker.c)
# build/names [dir]: names (ideas, the letter entry completing words, a keyboard typing)
$(call tool,names,t,$(LKT_) checks/hal_names.c)
# build/spring [dir]: a picture of a spring after it has run (hal_spring.c)
$(call tool,spring,t,$(LKT_) checks/hal_spring.c)
# build/diary [out.bin]: the play diary; out.bin is its blob, for build/report
$(call tool,diary,t,$(LKT_) checks/hal_diary.c)
# build/trail [out.bin]: the trail (what a visit did, in order), for build/report --trail
$(call tool,trail,t,$(LKT_) checks/hal_trail.c)
# build/report [-h]: what the play diary says (saves/blob16.bin, or a file; --hex: the Pico's "blob 16" over USB)
$(call tool,report,plain,checks/hal_report.c checks/hal_report_trail.c src/items.c)
# build/night [dir]: the night sky, the music's scales, the welcome's LAST TIME line
$(call tool,night,t,$(LKT_) checks/hal_night.c)
# build/framecap [dir [scene...]]: one frozen frame split into passes (depth, kind, light, shadow, raw tile colour, dirty rects) read out of the
# real renderer by its LK_DEV capture hooks (render.c); make capture-lk OUT=dir writes PNG + meta.json (default build/capture), see checks/hal_capture.c
$(call tool,framecap,t,$(LKT_) checks/hal_capture.c)
# build/mockland DIR [scene...]: the land under the design mock screens (blank/mock/mock.py), LK_DEV picture tool, not a check
$(call tool,mockland,t,$(LKT_) checks/hal_mock.c)
# build/worldrec OUT.json [TICKS]: the window's and the far grid's growth during a scripted walk, read from the game's own state (checks/hal_worldrec.c)
$(call tool,worldrec,t,$(LKT_) checks/hal_worldrec.c)
# build/textures OUT.json: the grown tiles with their growth steps (grow.c stopped early under LK_DEV), for the explainer site
$(call tool,textures,t,$(LKT_) checks/hal_textures.c)
# build/clips SCENE OUT.raw [FRAMES]: raw frames of scripted real play for the explainer site's clips (hal/clips.sh runs ffmpeg)
$(call tool,clips,t,$(LKT_) checks/hal_clips.c)
$(call tool,clips-coop,lkcoopd,$(LKT_) checks/hal_clips.c $(CP)hal/svc_net_bsd.c)
# build/craft [dir]: the craft pass (milestone 6) against HISTORY.md's bands
$(call tool,craft,t,$(LKT_) checks/hal_craft.c)
# build/tiles [FILE.ppm [SEASON]]: every grown tile (grow.c) checked for what grew it (beds, moss in cracks, ripples,
# fissures, cured grass); with FILE, each drawn by look in a season
$(call tool,tiles,t,$(LKT_) checks/hal_tiles.c)
# build/meadow DIR: four top-down pictures of the ground round the spawn, to look at the grass over a wide area
$(call tool,meadow,t,$(LKT_) checks/hal_meadow.c)
# build/whole [dir]: one game (milestone 8): mood, feedback, creatures, water, presses, motion
$(call tool,whole,t,$(LKT_) checks/hal_whole.c)
# build/pets: the pets' bond (mobs.c)
$(call tool,pets,t,$(LKT_) checks/hal_pets.c)
# build/hunger [dir]: the food signs (lightkeep.c food_signs, items.c leaf_apple): a hungry player sees where food is; apples drawn are the roll's odds
$(call tool,hunger,t,$(LKT_) checks/hal_hunger.c)
# build/fish: fish and fishing (fish.c): bites by spot, hour and cold, rises, sizes by depth, skill over chance, the fight, food
$(call tool,fish,t,$(LKT_) checks/hal_fish.c)
# build/raft: the raft (raft.c): speed 3x the walk, never on land, out and in, the save, a rider unbitten
$(call tool,raft,t,$(LKT_) checks/hal_raft.c)
# build/otter [dir]: the otter (small.c otters, fish.c fish_stock, signs.c otter_sign): its place by the take, its hour, its flight, the bites round it, a landed fish, its signs
$(call tool,otter,t,$(LKT_) checks/hal_otter.c)
# build/oldprofile: an old profile (album bits, hat) still loads; finds survive a save; a world saves and plays on
$(call tool,oldprofile,t,$(LKT_) checks/hal_oldprofile.c)
# build/power [rounds] [seed]: turning it off never loses play (PLAN 19 step 6): power cuts at random frames and inside saves on the board's flash store; a cut loses at most the autosave's limit and the world always loads; START held 2 s saves and shows the wallpaper; the erases a save costs
$(call tool,power,tf,$(LKT_) $(CP)core/flashstore.c checks/hal_power.c)
# build/bigbuild [seeds [changes]] | --seed S: 100,000 block changes into flash regions with saves, power cuts and reloads; every change reads back (PLAN 19.9 12b)
$(call tool,bigbuild,tf,$(LKT_) $(CP)core/flashstore.c checks/hal_bigbuild.c)
# build/climate [seeds] [out.ppm]: the climate (climate.c) against a real map: belts, altitude, rain shadow, trees, a zone's edge as a belt (-e: one desert rim, a block a character)
$(call tool,climate,p,$(LKT_) checks/hal_climate.c)
# build/wild: the wild and the weather (mobs.c): animals under cover in rain, a storm's dark slows the sun's burn, a rainy night sends one more
$(call tool,wild,t,$(LKT_) checks/hal_wild.c)
# build/life: the living land (eco.c): live cells stay their climate's, rise and fall each year, lands differ, a hunted cell recovers, a left one fades back, a world loaded is its climate's
$(call tool,life,t,$(LKT_) checks/hal_life.c)

# build/kinds [sheet.ppm]: a wild one's looks from its genes (kinds.c): 8 texels a block, Bergmann, Allen, Gloger, its ground,
# the winter coat, a light belly, side eyes, a pet's patches, many looks; seven body plans from one skeleton by the land
# (each made somewhere, two grazers of a land never one plan); readable: any two plans' outlines 8+ texels apart, every
# one met nearest its own plan's, its steps too, no lone texel or hole. build/kinds sheet.ppm plans.ppm draws them
$(call tool,kinds,t,$(LKT_) checks/hal_kinds.c)
# build/hunt: the land's hunter (a fox, mobs.c): takes the young, not a grown hare in the open nor a big boar, rests when
# fed, keeps from you, comes only where its cell has hunters, and one you kill is one fewer there
$(call tool,hunt,t,$(LKT_) checks/hal_hunt.c)
# build/slots: the 8 mob slots go by need (mobs.c mob_slot, LIFE.md 4.1): the lowest need goes to cover first, never a guard, no mob taken in
# sight, and a night's Gloom still comes when every slot is a grazer's
$(call tool,slots,t,$(LKT_) checks/hal_slots.c)
# build/harm: harm from hunters (mobs.c hunter_mind, life.h, LIFE.md 12): only a hunter whose window (pack, hunger) holds 70 kg and who is bold;
# signs before every bite; light drives it off; 2-4 days after full moon 2-6x the nights round it (R8); a Gloom's night plus theirs is bounded
$(call tool,harm,t,$(LKT_) checks/hal_harm.c)
# build/loop: the Minecraft-only test (PLAN 17.5 3-4): a farming, storing player over 6 nights through the game's own spawn: rich meets hungry hunters by night 1-4, lean fewer,
# neither wins over 60%; light at the store, baseline (bands with --bands)
$(call tool,loop,t,$(LKT_) checks/hal_loop.c)
# build/nights: the real night (PLAN 19.7): a bot per policy lives night 1 on many lands; nothing <= 40%, torch or hole >= 80%, stone sword 40-80%, every first bite after a growl
$(call tool,nights,t,$(LKT_) checks/hal_nights.c)
# build/dawn [dir]: the dawn card (PLAN 19.5 step 8): after a night (slept in a bed or walked to the end) one card with the new day and the night's facts (bites match the trail, the ripe wheat counted); none on a plain boot, a bed by day, a new world, a death, creative, nights off; it closes by itself
$(call tool,dawn,t,$(LKT_) checks/hal_dawn.c)
# build/signs: a sign for each sound that says "act" (PLAN 19.5 step 10, SOUNDS.md Signs): hunter growl, fox bark, bird scold, gush, bite, hunger each change the picture the frame they happen, sound on or off
$(call tool,signs,t,$(LKT_) checks/hal_signs.c)
# build/first: the first 10 minutes (PLAN 19.8 step 9): over 50 seeds the start's tree (in view), stone, fuel and food distances and the first dusk's minute are in their bands; a naive bot reaches wood, table, pick, stone, torch
$(call tool,first,t,$(LKT_) checks/hal_first.c)
# build/stuck: the "if stuck" signs (PLAN 19.8 step 9 part B, src/stuck.c): a stuck player sees each within its time + 2 s and the picture changes where it shows; one who did the thing, and creative, never see it
$(call tool,stuck,t,$(LKT_) checks/hal_stuck.c)

# build/measure: the board's measuring run (src/measure.c, pico/CMakeLists.txt LK_MEASURE) on the Mac's clock; about 65 s. Not in the checks: ./board-measure.sh --test
$(call tool,measure,meas,$(LKT_) $(CP)core/flashstore.c checks/hal_measure.c)

# build/dev: one night or camp in real survival, fast (./dev.sh run; src/dev.c). Not in the checks: a developer tool
$(call tool,dev,t,$(LKT_) checks/hal_dev.c)
# build/fauna: wild ones made by their land, no fixed species: masses by cold and openness, every plan and hunter's
# name somewhere, the small met more (heads), speed (Hirt), flight and blows, prey (Carbone), herds (Jarman) by mass
$(call tool,fauna,t,$(LKT_) checks/hal_fauna.c)
# build/flora: wild plants whose form comes from their place (reeds, ferns, grass, cushions, cacti, herbs): the rule by
# condition, every form in a world, density as the model has it, pictures that differ and follow the seasons, picking
$(call tool,flora,t,$(LKT_) checks/hal_flora.c)
# build/floor [dir]: the land's plants and fungi from its cells (climate.c, eco.c): mushrooms under the crowns by the
# fungus, autumn and rain, the wood's own kinds; a grazed cell's bare ground and fewer flowers; drawn and picked
$(call tool,floor,t,$(LKT_) checks/hal_floor.c)
# build/water: water by the weather and the moon (climate.c, world.c): rivers rise and fall with the rain, the tide, ice, springs
$(call tool,water,t,$(LKT_) checks/hal_water.c)
# build/air: the air (climate.c fog, render.c the view's fog): TFC's fog rule (a morning in ten, 4-12 o'clock, valleys, wet land), the view's fog nearer and whiter
$(call tool,air,t,$(LKT_) checks/hal_air.c)
# build/moon: moonlight (sky.c moon_light): a week of bright and of dark nights a month, a full moon's night a step lighter, Glooms out 30-80% of a new moon's, grazers out by a full moon
$(call tool,moon,t,$(LKT_) checks/hal_moon.c)
# build/builder: the BUILD world: flat ground, the builder's blocks, no harm by night, a placed block survives a save and a load
$(call tool,builder,t,$(LKT_) checks/hal_builder.c)
# build/bow: the rainbow (sky.c): it stands 45 s when the rain stops by a low sun, opposite the sun, high and wide; none at noon, from snow, while it rains
$(call tool,bow,t,$(LKT_) checks/hal_bow.c)
# build/eclipse: eclipses on their real dates (sky.c, Meeus): NASA's 2017-2027 found, the century's count; a total one's noon is night, an annular one a ring of fire, a lunar one's moon copper
$(call tool,eclipse,t,$(LKT_) checks/hal_eclipse.c)
# build/aurora: the northern lights (sky.c): a night in 4-2 at the auroral oval, rarer at its edge, never in the middle latitudes, by day or under cloud; green curtains poleward that shimmer
$(call tool,aurora,t,$(LKT_) checks/hal_aurora.c)
# build/trees [dir]: a wild tree's shape from the world (world.c tree_plan): alone or in a wood, its water, the tree line,
# the wind, gaps, giants; whole trees, the land holds them; dir: a sheet of every kind side on and views in the game
$(call tool,trees,t,$(LKT_) checks/hal_trees.c)
# build/plants: plants (climate.c cover_column, lightkeep.c bees): under a tree's crown the grass thins, no flowers or young trees; an old field left goes to young trees; flowers by a field give a tenth more wheat and bees over them by a warm day
$(call tool,plants,t,$(LKT_) checks/hal_plants.c)
# build/walk [seed]: a walk through four lands scored as a walker meets it (ALIVE.md): seen, heard, moving, kinds, own, dead
$(call tool,walk,t,$(LKT_) checks/hal_walk.c)
# build/seasons: the season a place shows (climate.c season_at): by its own warmth, the thermal seasons (SMHI), not the calendar; belts, hemispheres, order, no flicker, in play
$(call tool,seasons,t,$(LKT_) checks/hal_seasons.c)
# build/chain: the three long chains of WORLD.md section 6 end to end (drought to fire to grazers and owls back; winter ice; the moon); fails if a link is missing
$(call tool,chain,t,$(LKT_) checks/hal_chain.c)
# build/farm: the farm (world.c world_tick, farm_wet): a crop by water within 4 blocks ripens in 60 s, dry in 120 s; nothing wilts or rots, a ripe crop stays ripe
$(call tool,farm,t,$(LKT_) checks/hal_farm.c)
# build/storm: lightning and thunder (storm.c) against the real storm: thunder 3 s a kilometre late, a bolt only out of a cumulonimbus, the flash by distance, the tallest struck, the ground current, fire in a dry year against a downpour, sand fused
$(call tool,storm,t,$(LKT_) checks/hal_storm.c)
# build/sound [dir]: the soundtrack's loudness, key, DC, low end, aliasing, melodies, duck, echo, limiter (the shipping 4,096 table: its RAM line is the game's)
$(call tool,sound,tg,$(LKT_) checks/hal_sound.c)
# build/sfxdump DIR: six UI sounds from audio.c as WAV (hal/sfx_dump.sh encodes them for the public page); not a check
$(call tool,sfxdump,p,$(LKT_) checks/hal_sfxdump.c)
# build/caves [seeds]: the caves as a player meets them
$(call tool,caves,p,$(LKT_) checks/hal_caves.c)
# build/gencost [seeds]: ns and hash4 calls a generated column (gen_column), on the Mac; the Pico's own count is ./prof.sh --update
$(call tool,gencost,p,$(LKT_) checks/hal_gencost.c)
# build/landtop [seeds]: how tall the land is over many seeds (PLAN 19.9: where the sparse upper half splits); a measurement
$(call tool,landtop,p,$(LKT_) checks/hal_landtop.c)
# build/arrive [seeds]: a new world's window made small first and grown ring by ring ends as world_load's (checks/hal_arrive.c)
$(call tool,arrive,t,$(LKT_) checks/hal_arrive.c)
# build/light: the light is exact: after every change to it, the window's light made again from the sources must be the same
$(call tool,light,t,$(LKT_) checks/hal_light.c)
$(call tool,mine,p,$(LKT_) checks/hal_mine.c)
# build/balance [seeds] [-v] : hundreds of seeds through world generation, against bands
$(call tool,balance,p,$(LKT_) checks/hal_balance.c)

# ---------- the album (ALBUM.md) ----------
# build/album [dir]: the soundtrack as 12 tracks at 44.1 kHz with its bands (default soundtrack/)
$(call tool,album,p,$(LKT_) checks/hal_album.c)
# build/cover out.ppm: the album's cover, drawn by the game's own renderer
$(call tool,cover,cover,$(LKT_) checks/hal_cover.c)

# ---------- the Pico host, without a board (PICO.md) ----------
# build/cores [frames] [seed]: the Pico's frame on two threads, exits 1 on a difference; --writes lists shared writes
$(call tool,cores,cores,$(LKT_) $(CP)hal/hal_cores.c)
# build/flash [rounds] [seed]: the board's save storage ($(CP)core/flashstore.c) on a simulated NOR flash
$(call tool,flash,plain,$(CP)core/flashstore.c $(CP)hal/hal_flash.c)
# build/eco [days] [seed] [knob=value] (make build/eco): the emergent-ecology model (ECOLOGY.md): cells of plant, litter, fungus,
# grazers and hunters with traits; persist, variety, fit to climate, two kinds, waves, recovery. Research, not in test-lk
$(call tool,eco,plain,checks/hal_eco.c)
# build/bodies [-v] (TABLE=src/eco_plans.h writes the table): the body plans each land's wild ones evolved
# (ALIVE.md step 7): trait histograms under selection, competition and migration from one ancestor; branching only when
# competition is narrower than the food, each plan where research puts it, each cause off takes its plan away
$(call tool,bodies,plain,checks/hal_bodies.c)
# the game's own tests on that storage instead of the RAM one (saves, albums, photos, journals): same pictures
$(call tool,headless-lk-flash,tmf,$(LKT_) $(CP)core/flashstore.c $(CP)hal/hal_headless.c)
$(call tool,shots-flash,tf,$(LKT_) $(CP)core/flashstore.c checks/hal_shots.c)

# build/isomap -h: map pictures of a saved world, to share (reads ./saves, never writes)
$(call tool,isomap,map,$(LKT_) checks/hal_isomap.c,-lz)


BINS := coop-check clips-coop dev sdl-lk-dev headless-lk headless-lk-night sdl-lk shots doors grave title gov gov-night chunk chunkcave places marker arrive \
        names diary trail report night craft whole pets hunger fish raft otter oldprofile power bigbuild climate wild life kinds hunt slots harm loop nights dawn signs first stuck floor water air moon builder bow eclipse aurora plants trees seasons walk chain farm storm bodies fauna flora sound caves balance \
        album cover cores flash headless-lk-flash shots-flash isomap tiles framecap mockland worldrec textures clips
$(call bins,$(BINS))

LK_CHECKS := light headless-lk headless-lk-night caves shots doors grave title gov gov-night chunk chunkcave places marker arrive names balance diary trail \
        report night craft tiles sound whole pets hunger fish raft otter oldprofile power bigbuild climate wild life kinds hunt slots harm loop nights dawn signs first stuck floor water air moon builder bow eclipse aurora plants trees seasons walk chain farm storm bodies fauna flora cores


all: headless-lk

# Browser build (brew install emscripten): make web-lk, then serve build-web/ (see WEB.md). web/shell.html is the page around it.
# gnu11 because EM_ASM needs it; saves persist in IndexedDB.
web-lk: $(CORE) $(LKG) $(CP)hal/hal_sdl.c web/shell.html web/font.py src/ui.c src/kit.c
	mkdir -p build-web
	python3 web/font.py src build-web/font.js
	emcc -O2 -std=gnu11 -DSDL_STICKS $(LKD) $(LKW) $(LK) $(INC) $(filter %.c,$^) -o build-web/index.html --shell-file web/shell.html -sUSE_SDL=2 \
	  -sALLOW_MEMORY_GROWTH -sEXPORTED_RUNTIME_METHODS=FS -sEXPORTED_FUNCTIONS=_main,_lk_fs_ready -lidbfs.js


# Everything the Pico host rests on that can be tested without a board. The firmware itself:
#   export PICO_SDK_PATH=...; cmake -S pico -B build-pico && cmake --build build-pico   (see PICO.md)
test-pico:
	@$(MAKE) -s -j$(NPROC) $(B)/cores $(B)/flash $(B)/headless-lk-flash $(B)/shots-flash
	build/flash
	set -o pipefail; build/cores 3000 1 | tail -2
	set -o pipefail; build/cores 3000 2 | tail -1
	set -o pipefail; build/headless-lk-flash 3000 1 | head -1
	set -o pipefail; build/shots-flash $(B)/out/shots-flash | tail -1


# CPU estimate: same game built for the Pico 2's core (Cortex-M33), run under QEMU.
# brew install qemu arm-none-eabi-gcc     (see $(CP)hal/hal_qemu.c for what is measured)
# Homebrew's arm-none-eabi-gcc has no libc; the Arm GNU toolchain in ~/.local/armgnu is used when it is there.
# Override: make ... ARMCC=/path/to/arm-none-eabi-gcc
ARMDEPS := $(wildcard $(CP)include/*.h $(CP)core/*.h $(CP)hal/*.h $(CP)hal/qemu/include/*.h src/*.h)
$(call armvar,$(CP)core/gfx.c $(LKG) $(CP)hal/hal_picoplay.c,$(GOV) -DLK_AUTOSTART=1 $(LKD) $(LK),$(ARMDEPS))

$(call hostvar,$(CORE) $(LKG),$(V_t))


# Starts straight in a survival world (no title screen) so gameplay frames are measured.
$(B)/qemu-lk.elf: $(CP)core/gfx.c $(LKG) $(CP)hal/hal_qemu.c $(ARMDEPS)
	$(call ARMIMAGE,-DLK_AUTOSTART=1 $(LKD) $(LK))

# The cost of flowing water alone, during a flood (see water_bench in $(CP)hal/hal_qemu.c).
$(B)/qemu-lk-water.elf: $(CP)core/gfx.c $(LKG) $(CP)hal/hal_qemu.c $(ARMDEPS)
	$(call ARMIMAGE,-DLK_AUTOSTART=1 -DLK_WATER_BENCH $(LKD) $(LK))


# make pico-play: play LIGHTKEEP on the Mac with the real Pico 2 binary (Cortex-M33 code under QEMU), shown in a
# window at the speed the Pico 2 would run it (hal/picoplay_view.c; PICO.md, "Play at the Pico's speed").
# picoplay-auto.elf starts straight in a world (as qemu-lk.elf does), for the check against cpu-lk.
$(B)/picoplay.elf: $(CP)core/gfx.c $(LKG) $(CP)hal/hal_picoplay.c $(CP)hal/picoplay.h $(ARMDEPS)
	$(call ARMIMAGE,$(GOV) $(LKD) $(LK))


# make pico-play-dev: the same window with the developer tooling (src/dev.h): LK_DEV_* variables of the window's environment
# reach the guest through a file (PP_DEV_ENV), F3 toggles the readout, the new-world screen has the creative row.
$(B)/picoplay-dev.elf: $(CP)core/gfx.c $(LKG) $(CP)hal/hal_picoplay.c $(CP)hal/picoplay.h $(ARMDEPS)
	$(call ARMIMAGE,$(GOV) -DLK_DEV -DLK_DEV_MENU -DPP_DEV_ENV $(LKD) $(LK))

$(B)/picoplay-auto.elf: $(CP)core/gfx.c $(LKG) $(CP)hal/hal_picoplay.c $(CP)hal/picoplay.h $(ARMDEPS)
	$(call ARMIMAGE,$(GOV) -DLK_AUTOSTART=1 $(LKD) $(LK))

# make pico-play PICO_ARGS=--native: the window at the Pico's original 320x240 (any picoplay_view.c option works).
PPELF = $(B)/picoplay.elf
pico-play: $(PPELF) $(B)/pico-play
	$(B)/pico-play --elf $(PPELF) $(PICO_ARGS)

# make pico-play-dev (LK_DEV_NIGHT=3 LK_DEV_FOOD=rich LK_DEV_START=1 make pico-play-dev, or ./dev.sh play --pico --night 3 --food rich).
pico-play-dev: $(B)/picoplay-dev.elf $(B)/pico-play
	$(B)/pico-play --elf $(B)/picoplay-dev.elf $(PICO_ARGS)

# make pico-play-native: the same window at the Pico's original 320x240 (= pico-play PICO_ARGS=--native).
pico-play-native: $(PPELF) $(B)/pico-play
	$(B)/pico-play --elf $(PPELF) --native


cpu-lk: $(B)/qemu-lk.elf
	$(QEMU) $<

# Real play on the Pico 2 model (pico-play, headless): walk+turn, fly+turn, diagonal flight; at most 5 % of each one's frames over 33.3 ms.
# ./scenes.sh (no --check) also runs the plain walk and flight and the cave rooms of seeds 2 and 4. Needs qemu and the Arm toolchain, like cpu-lk.
scenes-lk:
	./scenes.sh --check

# The same build on arcsim-gem5's Pico 2 model (flash cache, banked SRAM, M33 timing): cycles, not
# instructions. GEM5=<gem5 build dir>/gem5.opt GEM5CFG=<arcsim-gem5>/configs/example/rp2350/run.py
GEM5FRAMES ?= 600
GEM5SEED ?= 1
$(B)/gem5-lk.elf: $(CP)core/gfx.c $(LKG) $(CP)hal/hal_qemu.c $(CP)hal/qemu/link_pico.ld
	$(ARMCC) $(subst hal/qemu/link.ld,$(CP)hal/qemu/link_pico.ld,$(ARMFLAGS)) -DLK_AUTOSTART=1 -DLK_GEM5=1 -DFRAMES=$(GEM5FRAMES) -DSEED=$(GEM5SEED) -DSVC_MEM_CAP=3840 $(LKD) $(LK) $(INC) $(CP)core/gfx.c $(LKG) $(CP)hal/hal_qemu.c -o $@ -lm -lgcc

cpu-lk-gem5: $(B)/gem5-lk.elf
	$(GEM5) $(GEM5CFG) --core arm-m4-proxy --model accurate --firmware $<

cpu-lk-water: $(B)/qemu-lk-water.elf
	$(QEMU) $<


# Every LIGHTKEEP check, built on all cores, then run in parallel by checks.sh (one line each; logs in build/log/).
build-lk:
	@$(MAKE) -s -j$(NPROC) $(addprefix $(B)/,$(LK_CHECKS))

test-lk: build-lk
	@./checks.sh

# make capture-lk [OUT=dir]: the frame-capture passes of the scenes as PNG (checks/capture_png.py), for the explainer site
capture-lk: $(B)/framecap
	@rm -rf $(or $(OUT),build/capture) && $(B)/framecap $(or $(OUT),build/capture) && python3 -I checks/capture_png.py $(or $(OUT),build/capture)


# The ARM builds take their flags from the command line, so they always rebuild.
.PHONY: capture-lk all build-lk pico-play pico-play-dev pico-play-native $(BINS) web-lk test-lk test-pico cpu-lk scenes-lk cpu-lk-water cpu-lk-gem5 \
        $(B)/qemu-lk.elf $(B)/qemu-lk-water.elf
