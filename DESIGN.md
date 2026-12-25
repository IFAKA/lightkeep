# LIGHTKEEP: the game as it is now

The current state, in one page. Why each piece is the way it is, with the research, models and bands.
When the game changes, change this file in the same commit.

**Where it is going (agreed 2026-12-19):** a survival sandbox for a console that
plays only this game, picked up in free moments. One in-game day is one sitting: power on into your world, a day
of gathering and building, a night of real danger from creatures that hunt you, a dawn card at sleep to stop on.
Cut so far: the photos, album and hats (step 2); the towns, regions, wonders, locked rings, sieges, light travel and
taming (step 3: the whole land is open from the start; pets are plain animals); the PLAN screen and its goal tabs, the
allocator and body heat (step 4: the pause menu is RESUME, PLACES, SETTINGS, SAVE). The tiny life (small.c, signs.c,
dens.c, kinds.c) is measured and the decision is pending (PLAN.md 19.5). The goals themselves stay as a count for the
daily race. Lines further down may still name a cut system in a research note; the code has none of them.

## What it is
A block-world game for a Raspberry Pi Pico 2 console (320x240, 30 fps, 400 KB RAM, 8 buttons + 2 sticks),
simulated on the Mac (`make sdl-lk`, `make web-lk`). Own code, art and names. The name: HISTORY.md, The name.

**The player it is tuned for** (milestone 10, the player): a try-hard who has played block games since 2012 and
Clash Royale for ten years. Fun is real decisions, where skill beats luck and beats stats, and progress means
building abstractions (a layer that does a solved chore for good) rather than bigger numbers. No endgame.

**BUILD** is the second choice on the new-world screen (START BUILD), for people who play to build (lightkeep.h MODE_BUILD): flat bare grass in every direction (no water, caves, ores, trees or structures), flight (jump twice), no harm, hunger or air, every block and recipe free and never used up, a block breaks at once, no night hunters, and the years away grow nothing over what you made. The hand starts with stone, planks, log, stone brick, bricks, glass, lamp, torch and paint. It is its own world; survival is unchanged and stays one game, one loop: the world's hungry animals answer what you grow and store (PLAN.md 17.3). Check: build/builder.

**Creative on normal land is for developers.** A build with `LK_DEV` has one for testing, the same world with only the player's powers differ: flight, no harm, hunger or air,
every block and recipe free and never used up, a block breaks at once and drops nothing, and the night's hunters come as ever but let you be (build/moon). `LK_DEV_MENU` adds its row to the new-world screen
(`make sdl-lk DEV=1`); every check builds with `LK_DEV` and still runs creative worlds. A creative save loaded in a build without
it is played as survival.

**The yardstick** (HISTORY.md, "What the best game means"): a player's lifetime return, judged like a
portfolio. Each driver of fun decays with exposure. The diary, tally and trail measure what play actually does.

## The rules every piece must pass (KEEPER, milestone 10)
1. No dominant answer: a choice whose best option wins over 60% of model situations is redesigned.
2. Skill compounds: a planning policy reaches goals about 80% of the time, a gut policy about 50%.
3. Every setback is preventable with what is shown; threats are announced with numbers.
4. The game keeps the books: every number a decision needs is on screen when it is made.
5. Generated content only generates choices.
6. No streaks, timers or penalties for being away; nothing decays or needs upkeep.
7. Fun over realism (the player, 2026-12-20): a real-world model (food webs, genes, climate, the real moon) is only a tool
   that makes variety and stories without hand-written rules. It stays only if the player can see it, act on it, or tell
   a friend about it. A model's number that no player meets (dens per memory window, a gene with no look) is a cost:
   cut it or turn it into a sign. When realism and fun disagree, fun wins.
Each piece's numbers come from a model in `hal/` (bands checked by `build/balance` and the drivers), then real play.

## Learned by playing (2026-10-21)
The game is learned from the world, not from text (HISTORY.md, Learned by playing):
- **Shown before told**: what can be used shows the **use mark** (four corners round the cross on a table,
  furnace, chest, door, bed or beacon); a way the hunters came in by wears to GRAVEL (their
  tracks); the night's first growl comes from the darkest way.
- **Told only after a try** (`/* answer */`: a pick too weak says so once the block has crumbled; the unlit trap at
  dawn) or **for a rule with no body** (`/* told: */`: the parents' time limit).
- **Hints only when stuck**: none are left (the goal how-to line and the wonder arrow were cut). The crafting screen also ends with the next pickaxe and sword above the best in the bag, greyed, with what each needs, so there is always something to want. The screen is compact: two rows of recipes, then the chosen one's needs, then the bag. When the recipes do not fit, tabs take the title's place (TOOLS, BASICS, PAINT; L turns them, the last one used opens again). Recipes otherwise show by possession: once their result or an ingredient
  is in the bag or the collection.
- **Nothing lives only in a menu**: the player does not pause to look for features. D-pad down in play is the one
  guide: its marker goes to a star, a present, home, the start.
- **The guide is one marker in the world** (guide.c, marker.c, kit_pin; PLAN 18): the same for every kind (a grave, a
  bed, a mark, the start, the way back's next point, a star, a present). Where the
  place is on the screen, by the renderer's own camera (yaw, pitch, lens), its icon (16 px, one size at any distance:
  a block is 46 px wide at 5 blocks, 4 at 60 and under 1 at 300) stands on a dark plate with a gold ring (so it reads
  over snow, sand, grass, water and cave dark alike) with the blocks to go on a label under it. Out of view (aside, behind,
  above, below) it is pinned to the edge of the free box (x 16-304, y 52-162 for its centre: clear of the toasts, the
  hearts, the hotbar) on the line from the view's centre toward the place, with a chevron on each edge it sits on, so
  the edge says left, right, up or down. Low on the screen its label goes over the icon, off the HUD. It clears on arrival
  (3 blocks, and under 4 up or down); a way back's target is the next point; no band at the top is reserved for it.
  A spot the player marked is also a candidate; a pet just named goes back to play.
- **A sign for each sound that says act** (SOUNDS.md "Signs", render.c pings): a hunter's growl or a pet's warning (red), a fox's night bark (orange), a bird's scold (yellow) and water breaking through (blue) also put a ring where they came from for 0.6 s, within 16 blocks, sound on or off; off screen, the screen edge toward the source glows and the ring sits on the guide marker's free box. Food at 3 or less outlines the food icons red and shakes them 1 px (not with reduced motion). Hurt, thunder, tool break and dusk already had signs. `build/signs`.
- `lint-ui.sh` refuses an instructing toast (PRESS, USE, DIG, FIND, LOOK...) not marked as an answer or told.

## The layers, from seconds to forever
| Scale | Piece | Files |
|---|---|---|
| seconds | Mine, place, craft (wood, stone, iron tools, torches that light 13 blocks, fading a level every 2 (Minecraft's torch halved), coal in clumps of about 6, furnace, farming); the cells' hungry hunters by night; water; caves | world.c, items.c, mobs.c, render.c, lightkeep.c |
| always | The night sky of the real date (moon phase, stars, a falling star to find); one soundtrack in one key | sky.c, audio.c |

Around them: pets (a bond that grows, mobs.c; milestone 13 cut their requests and finds; no hats), finds (items.c: a life seen close, in front, not behind a block that stops light, checked where the life is ticked, never in the draw, is kept as a bit, the last 15 of the profile's found bits being the **lives** of LIFE.md; the bits are the profile's last word, so an older profile loads with every old find; there is no album screen, no camera and no photo wall: PLAN.md 19.5 step 2 cut them with the hats and the wardrobe)), places and the way home (guide.c), the player's own
plan, said back at goodbye and welcome (plan.c), the title's moving picture (title.c), name ideas (words.c),
saves (save.c).
Power on goes straight into the world played last, standing where it was left, with the fade-in and no menu (`boot_world`, lightkeep.c); the title shows only on the first boot, after a deleted last world, when the daily play limit is up, or after a quit (the paths below).
Every quit to the title (the pause QUIT, the goodbye card, REST) ends on a wallpaper (SC_SEEYA): the title's picture and logo, no menu; any button goes on to the title.
Saving never needs a button: a change to the world or the bag is saved at the latest 30 s later (sooner, 10 s, when the player stands still; at once at dusk; the pause, sleep and a new day also save), so cutting the power loses at most 30 s of play; while a hunter watches or chases you the busy save waits (a save stops the chip 125-300 ms, not mid-fight) up to 90 s, and a quiet second still saves. Holding START for 2 s saves and shows the wallpaper (SC_SEEYA); a tap still pauses (lightkeep.c autosave_tick, build/power).
A refused save (slot full, flash fault) is never silent: every save goes through save_now (lightkeep.c); a refusal toasts COULD NOT SAVE (once for autosaves) and is counted (TK_SAVE). SAVE AND QUIT then stays in the world, the pause screen says COULD NOT SAVE: FREE SPACE and the row reads QUIT WITHOUT SAVING; pressing it again leaves without saving.

KEEPER also means: the night's danger as a HUD number (HUNTERS on you / their pack, shown only while one is), and a death drops the bag where the
player fell, marked in PLACES.

Coats and gem tools (PLAN 13 a+b, items.c, lightkeep.c coat_cut/wear_coat): one coat is worn (select it, press use; it swaps with the worn one). HIDE COAT (5 hide; hide = 2 raw meat + 1 plank at the furnace), IRON COAT (5 iron bars), GEM COAT (6 gems + an iron coat): a night hunter's bite does 75%, 55%, 40% of its damage (the cut kept as hundredths, so a 3-hp bite is 2, 2, 1). Each bite taken wears the coat by 1 (30, 60, 110 bites), then "YOUR COAT FELL APART". Shown, not told: the hearts' outline takes the coat's colour (brown, silver, cyan) and a line under the hearts shows what is left. The coat and its wear are the last 3 bytes of the save (older saves: no coat). Gem tools (a 4th tier): break speed 9 (iron 6), 950 uses (iron 500; every tool lasts twice what it did, PLAN 14d: wood 120, stone 264, iron 500... at 10% left one toast "YOUR TOOL IS WEARING OUT", once per tool), gem sword hits 13 and gem axe 19 (iron 10, 14). Trail: TK_COAT (put on), TK_BROKE with the coat id (worn out).
Real nights (PLAN 19.7, mobs.c night_spawn): every survival night a hunter stalks you, 1 on nights 1-2, 2 from the third night, 3 from the sixth (gentle nights: 1, and a bite is 1). It is the land's own fox kind at 30 kg or more (over the 25 kg bite floor) with 6.25 times the land's hp, comes 16-21 blocks off 10 s after dusk (30 s after one is gone), and goes at dawn. Signs first: it watches (its eye shines, one bright point in the dark, render.c add_sprite; only while it is unlit), then the growl, then it closes in and bites 3 hp every 1 s; a lit cell (light 4 or more) drives it off, a hole with a block over you cannot be bitten, a stone sword (7) needs 8 blows and it backs off only 2 frames after one. The first night of a world (day 1) is calm: the hunter comes, watches and growls, and never closes in or bites, so the raid on the wheat is the one thing that night teaches (build/nights: nothing done, no bite in 10 nights). Bands (build/nights, night 2): nothing 0 percent survive (band under 40), torch and hole 100 (over 80), stone sword 62 (40-80; a blow pushes it back 0.36 of the full knockback, mobs.c NH_BRACE). No Gloom: it is the same fox that the cells make, only always there at night. Each night's end is one TK_HARM event (arg 4, bites, light, night number) for build/report. NIGHTS_NONE has none; creative none. The DELVER (mobs.c delver_mind; shown name DELVER): from night 3, about 1 night in 3 (hash of seed and night, no save data), one of the night's hunters is a delver instead. Sign first: at dusk a low rumble (SFX_RUMBLE) and gravel dust at your feet; it rises 12-18 blocks off out of a small gravel heap, pale and eyeless (the low stalker body, no eye-shine). It hunts by sound: it walks to you (0.09 a frame, a hunter's pace) only for 3 s after you make noise (move faster than a slow walk, dig, place, swing, take harm: mobs_noise()), and wanders when you stand still. Light does not drive it off; under a roof it digs down a block (the layer under it) every 3 s, so a hole does not help; a stone sword needs the same blows and it keeps 0.15 of a blow's knockback (DV_BRACE). Bands (build/nights, forced on night 2 so it comes alone): nothing 0, torch 0, hole 27 (all under 40), sword 64 (40-80), standing still 100 (over 70). Dawn card: "A DELVER CAME". Trail: TK_HARM events with arg bit 64 (0 rose, 1 rumble, 2 bite); build/report prints them as a delver's.
Coats and gem tools (PLAN 13 a+b, items.c, lightkeep.c coat_cut/wear_coat): one coat is worn (select it, press use; it swaps with the worn one). HIDE COAT (5 hide; hide = 2 raw meat + 1 plank at the furnace), IRON COAT (5 iron bars), GEM COAT (6 gems + an iron coat): a night hunter's bite does 75%, 55%, 40% of its damage (the cut kept as hundredths, so a 3-hp bite is 2, 2, 1). Each bite taken wears the coat by 1 (30, 60, 110 bites), then "YOUR COAT FELL APART". Shown, not told: the hearts' outline takes the coat's colour (brown, silver, cyan) and a line under the hearts shows what is left. The coat and its wear are the last 3 bytes of the save (older saves: no coat). Gem tools (a 4th tier): break speed 9 (iron 6), 475 uses (iron 250), gem sword hits 13 and gem axe 19 (iron 10, 14). Trail: TK_COAT (put on), TK_BROKE with the coat id (worn out).
The start spot (PLAN 19.8 step 9 part A, world.c world_spawn_tree / world_spawn_plant / world_spawn_coal): a new survival world starts on flat ground (within 2 blocks of the feet in a ring of 5) where a grown tree's trunk stands 3-7 blocks off, reached by a clear walk and a clear eye ray, and you face it about 17 degrees off centre (rule of thirds: the side alternates with the seed), so the horizon and sky show. The search eases in three steps if the land has none (flat with a tree near, flat, any plain). It looks in the player's own land, looked up from the host's time zone each time a world is made, with the half of the world (green fields, forest, desert, snowy land; green fields where the zone is unknown, as on a bare board). There is no picking: only another time zone or a friend's world code gives another land. A world code carries its land, so the same code starts in the same place for everyone. Only the start is in that land; every land is still around it. A desert or snowy start has green land within 96 blocks east and starts with a planted tree; with none of that land in 4,000 blocks it is green fields (200 seeds: green 200, forest 197, snowy 191, desert 182 in their land). A world made in the real winter outside the snowy land starts on ground that does not freeze (winter at the start in 4 of 200 green-field worlds); a snowy one starts under snow (191 of 200). The daily race starts in green fields for everyone. A land with no such tree gets a small one planted 4-6 blocks off (4 logs, a leaf ring and 5 leaves; 17 edits of 6 B) or, last, a sight line cut through the leaves; the start guarantees stone and coal in the open sky (world_sky_face: a face with an air neighbour that has the sky above it, within 3 blocks up or down of the feet; a cave pocket does not count): a land with no such stone 6-16 blocks off in view gets a bank breaking through the turf (6 stone and 2 coal ore on a 3 x 3 patch, 8 edits, and up to 6 leaves cut over it, 6 B each; in view first, else any way round), and a land with stone but no such coal gets one of those stone faces turned to ore (1 edit). Day 1's dusk is at 66 percent of the day in every season (7.1 minutes after the start, because the clock starts 48 s in); other days keep their season's. build/first (200 lands with --wide, 50 plus a bot on 20 by default, one process per core; --seed S one land): wood in view within 8 blocks, tree 3-7 blocks and 10-25 degrees off centre, trunk under 40 percent of the view (a 1-block trunk at 3-6 blocks fills 12-24 percent of the width, so under 15 percent cannot be had), sky-open stone within 16 and coal within 24 (every land, not only in view), food within 24, dusk at minute 7-9; at most 10 percent of lands may miss a view band; a land with no plain ground in 4000 blocks is not judged. A naive bot's minute of each first.
The if-stuck signs (PLAN 19.8 step 9 part B, stuck.c; survival only, never creative, no text, no save data: "done" is the existing goals G_LOG, G_TABLE, G_STONE, G_TORCH, the counters last one session and restart in a new world): 90 s with no wood, the nearest tree trunk in view (or the start tree) shakes and drops leaf motes; 60 s holding wood and no table made or held, the bag slot with the wood pulses once (ui.c slot_gained); 120 s with a pick and no stone mined, up to 3 bare stone faces in view glint; at dusk with no torch ever placed, the sky turns amber 20 s early and one far hunter growl plays with its red ring (PING_HUNT); 60 s holding a made table with no pick yet (never put down), the table's bag slot pulses once and light rises from the ground 2 blocks ahead where it would stand (the trail's TK_HINT arg has bits 0-3 zero for this sign). Each sign fires at most 3 times (retry each 8 frames until its target is in view) and each firing is one TK_HINT trail event (arg: sign, count, minute). build/stuck (5 signs): 4 lands per sign (12 for stone, which needs bare stone in view), each inside its time + 2 s, the picture differs from the same frame with signs off, none fires after the player did the thing, none in creative.

The computer's other facts show only in the world, never in text, and nothing is sent anywhere. With a known place and a
clock, a new world opens at the player's hour: morning, midday, or (evening and late night) the golden hour before dusk.
Far north, summer days are longer and winter days shorter; in the tropics they hardly change. From 20 December to 5
January a new world has a lit post by the start, and on New Year's night lights burst over the player. A system set to
reduce motion starts with VIEW MOTION calm. A PlayStation pad's button names replace A, B, X, Y in the hints. A bare
Pico knows none of this unless its copy was made with web/pico-install.html (time zone, install date, reduce motion).

The dawn card (PLAN 19.5 step 8, mobs.c dawn_card): when a night you were in ends, sleeping in a bed or the clock's dawn, a toast shows the day and the night just lived ("DAY 4: NIGHT 3 SURVIVED"), one line of the hunters from what the game counted ("A HUNTER BIT YOU 2 TIMES", "YOUR LIGHT DROVE IT OFF", "A HUNTER CAME, NO BITES", "NO HUNTER CAME NEAR") and, only if a crop ripened in the dark, one of the wheat ("35 CROPS RIPENED"). At most 3 lines, 3 s each, no button needed, never blocks play; no streaks, timers or come-back asks; none in creative, with nights off, after a death, on a plain boot or a bed by day. TK_SLEEP arg 1 logs it (build/report); build/dawn checks it.
Food: hunger takes 2 points a minute in play, stops healing (under 16), and at food 0 costs 1 hp every 4 s (8 s on gentle nights) down to 2 hp; hunger alone never kills. Wild food (apples from leaves, a boar's meat, fish) comes at fixed odds (PLAN 14e): an apple on 1 leaf in 11 of those that are no sapling, whatever the hunger, the stock or the season (the year's average); meat 1 to 3 (half from a young boar); a fish keeps 1 + its size, at most 4. Farms keep
their yield.
An apple is seen before it is picked: a leaf holds one when a hash of its place falls under the same odds the leaf's
drop had (items.c leaf_apple, one crop a season, nothing stored), drawn as a red round with a shine on the
leaf, and breaking that leaf gives it (a plain leaf never does). Hungry with nothing to eat (stomach 13 or under, under
an apple's worth carried, not creative or daily), food in view gets a sign: a small apricot star of its own light in
the open beside an apple, on an eatable mushroom, over a boar near and ahead, only where the eye sees it (no block
between), a look every 0.8 s at stomach 13 down to 0.2 s near empty; gone once you carry food or eat over 13. Never
told; raw meat eaten the first time answers that a furnace makes more of it. food_sign_at is the hook for fish
(build/hunger).

Fish (fish.c, ALIVE.md 10): a FISHING ROD (3 sticks and a sapling at a table) casts a bob where you aim, up to 16
blocks. No fixed kinds: a fish is a size, bigger in deeper water (one block: 0.13 kg on average, six: 2.9 kg; the catch shows its kg). A bite
comes 3 to 8 s after a cast in water 2 or more deep, 6 to 14 s in a one-block shallow; a fish seen within 2 blocks of the bob makes it
1.36 times faster, a worm on the hook halves it. Nothing else changes it (no hour, season, cover, warmth, moths or fished-out spot);
there is no water to cast into under ice. Shown first: rings rise where fish are, four times as many at dusk, a
big one jumps; hungry, a rise glints like other food. The bob dips (a nibble, a plip), then goes under (a plunk): strike in half a second to a second. On the
line the fish runs and rests by its mass; a tension bar under the cross and the line's colour (white, yellow, red)
show the pull: reel while it rests, let a run take line, turn your view away from its run to tire it. Reeling against
a run snaps the line; 40 blocks out it breaks. Landed: RAW FISH by the wild food rule (it stays in build/food's band
at 0.5-4x the need), cooked at a furnace. Saved: the best fish's grams and the count (4 B). TK_FISH logs each cast,
strike, loss and catch with its size. build/fish (25 checks).
Raft (raft.c, PLAN 13c): RAFT, five planks at a table. Use it on water 2+ deep with no land within 1.3 blocks and it floats there
(one a world; a second use moves it; the break key at it takes it back into the bag). The use key at it gets in; the stick
drives it on the surface at 2 times the walk (8.6 blocks/s against 4.3, build/raft; 3 times made 8% of frames over 33.3 ms on the Pico model, because the world streams a row of 48 columns per block moved: raftscene.sh), it turns to its heading, it never
reaches land (it stops 1.3 blocks off the shore), and the use key gets out where it floats. A hunter's bite does not land on
a rider (player_hurt, a patch); hunters swim and reach it, so the guard, not a shore, is the protection (mobs.c could make them pace the
shore). Shown by its sprite on the water and the item's picture, no toast. Saved: 20 B after the eco tail (older saves: none).
TK_TRAVEL at getting out: the trip's blocks. A flat sprite, one add_pal a frame when afloat.
Fish seen in the water (LIFE.md 4): in clear water 1-2 blocks deep, by day and out of the rain, fish show as dark
shapes cruising under the face: a single one by its size (forked tail when near, a dash far off), small ones under
0.1 kg as a school of 3-5. Each 2x2-block square shows one in a 30 s slot by the depth, and a cast within 2 blocks of one
bites 1.36 times sooner. None in deeper, murky (a lush bed) or dark water. Walk within 2 blocks and they dart off with a swirl
and stay away 40 s (a look only: no bite changes); sneak and they stay. TK_FISH 7 logs each scatter.
Tiny life found by its rim (the readability pass, LIFE.md's risk "too much on screen"): a worm, a frog, a mouse, a dragonfly and a bird on the
ground or a trunk are drawn with a rim one screen pixel (a ray, 2x2) wide round the body, outside it, in the body's own
colour at an eighth (a shade-matched outline, not black), and every row of the shape at least a pixel; the frog's gold
eye shows sitting and leaping, a worm has a wet shine. At 3 blocks each covers 24-47 ray pixels, 3.5-6 across, and a
third to two thirds of them stand at 3:1 against what they cover, by day, at dawn in rain and on a soaked night
(build/fauna, found).
Worms after rain (LIFE.md 5): in rain, and on soaked ground after it, pink worms lie on open grass and dirt, most at
night and at dawn, none on dry ground, under snow, in the cold, or near a placed light (4 or more). Nothing is stored:
each 2x2-block square rolls in a slot of a 16th of a day. A break press on the block picks one up (WORM); a spade of
grass or dirt (any shovel) turns one up 1 time in 4, rain or not. A worm in the bag goes on the hook at the next cast
("A WORM ON THE HOOK", an answer) and halves the wait until a bite takes it; a cast reeled in unbitten keeps it.
By day in rain thrushes and crows come down to the worm ground (outside the place's bird count). TK_WORM logs each
worm walked by, picked, dug, hooked and each bird that came.
Frogs and tadpoles (LIFE.md 6): frogs sit on banks (grass, dirt, sand or gravel beside water a block or two down),
as many as the place holds (frog_k: the land, wet most and dry least, the season, none under 5 C or in winter), at
most 2 near, half as many by a river; nothing is stored: each bank rolls in a 45 s slot. A walker within 3 blocks
makes one plop in (a ring and a plip); its eyes show at the water's top for a while. A sneak gets within 1.2, and a
break press there takes it (FROG); it is no bait.
On warm nights (the pond 13 C up) frogs call from the nearest still water within 32 blocks, louder as you near it,
twice as often after rain, half by a river: a croak on the plain and in the cold, a trill in the dry land, a tree
frog's crek in the wet land. While the year warms toward its peak, black tadpole clouds wriggle in shallows 1-2 deep
of 6 C up, fewer where fish are many; none after the warmest day. TK_FROG logs plops, catches, hooks, the chorus and
tadpoles seen.
Three more sounds come from where the creature is (audio.c, small.c, SOUNDS.md): a heron flushed croaks once as it lifts
(a harsh falling note of 0.4 s) and, at dusk and dawn, one standing within 16 blocks now and then does (about once in two
minutes); bats in the air at night tick (very high, faint) and flutter, a few times a minute each, more near their roost;
under a roof the cave has its own sounds by zone (dens.c): a drip every 3-8 s in the deep with a long echo, a cricket's
chirps at a mouth and in a roost where cave_life is (none in the deep), a low air tone at a mouth. They fade in as you go under and out as you
come up (about 2 s) and sit under the music (ambience band; the tone is in the key). TK_HERON 9, TK_BAT 4, TK_CAVE 3 log them.
Bats and moths (LIFE.md 7): on dry evenings of 5 C up (more toward 12 C) bats come out 20-35 game minutes after
sunset, two near at most, fewer after the first two hours, home half an hour before dawn. Each comes from the roost
the night's sweep found within 24 blocks (a cave mouth first, then an old tree or snag), flying out of it, or in from
farther off; it feeds a minute or two at a spot in a jinking loop, then moves on: to a light with moths first, then
over water (six times a column of open ground), a clearing in a wood twice open ground, never over leaves. On warm
nights (13 C up, all from 18 C), dry, half under a bright moon, moths circle each placed light open to the sky (the
3 nearest within 16 blocks) and the light in your hand, up to 4 each. Moths at a light are only to look at: they change no bite. TK_BAT logs bats out (from which roost, to what), moths at a
light and bats hunting at one.
Heron, dragonflies, striders, crayfish (LIFE.md 8): a heron (SK_HERON) wades still in water 1-2 deep, mostly at dawn
and dusk (4 times as likely as at night, 2.7 as by day) and in proportion to the take (fish_rate: the water's depth, so 2-deep
more than 1-deep: its chance in a cell is the rate over 200, none under 40); it is drawn tall and grey, a long pale S neck, a
yellow dagger bill, a black crest, thin legs and a ripple ring where they enter the water, its feet in a water block; flying,
broad slow wings with dark tips, the neck folded, the legs trailing. Every few seconds it may
strike, taking a frog on the bank within 4 blocks or a fish the life.h window holds (a miss now and then). It flies off
slowly, away from you, at 14 blocks when you walk and 8 when you creep. Dragonflies (SK_DART, 2 at most; from above, a long thin body and two pairs of clear wings that flicker) hover and dart
over water only on a dry, mostly clear day of 15 C up (all from 20 C), none in rain or at night, and swerve off at 3.5
blocks. Wind is not modelled: calm means no rain and little cloud. Water striders (no slot, hashed) stand dimpling
still water in the warm season, never on a river. A crayfish (hashed) sits in clear shallows over stone, gravel or
sand; the break press catches it by hand into I_CRAYFISH, food (no bait);
herons eat it. TK_HERON logs herons seen, flushes (walking, creeping), strikes, crayfish seen, caught, on the
hook, striders and dragonflies seen, and the otter (codes 10-15).
It is drawn from pictures made ahead on the Mac (tools/boatart.c, src/boat_art.h): a floor, four walls and two oars that row with the distance ridden. Riding, one flat picture is laid across the screen like a floor (render.c view_boat); from outside (your parked boat, a friend's online) one of 8 pictures by the side you see it from; riding, your eye sits low (1.1 blocks) and your empty hand is out of sight.

Otter (SK_OTTER, 8 kg): on water with fish take of 140 and over (a heron's 40 times (8/1.5)^0.75), most at dusk, then night, shy and never a
danger. It swims with head and back out and a wake, dives (rings, bubbles), comes up 3-6 blocks on, and hauls out onto the bank to eat a
fish; it dives away at 12 blocks of a walker and 6 of a creeper. A fish
you land within 6 blocks of one may be taken (half the time, "AN OTTER TOOK IT"): no ground items exist, so it is decided at the landing.
Signs on the banks of fish water: spraints and a muddy slide (signs.c, no stored data). No save data added.
Your food and its mice (LIFE.md 9): a cell is 16 B now and holds a food term, store eaters and the hunters' boldness. The game has
no item containers yet, so your food is the blocks you placed: a crop (a ripe one 4 units, young 1-2). A chest is no food (it holds
nothing of yours), and a place to shut food away (a granary, a barn: R7, the lasting answer) is not built yet, so nothing is
sealed now. eco.c sweeps the edits 128 a frame and gives each of the nine live cells its food and
its lights (a placed light 4, up to 15). Mice (store eaters, R9) breed to 0.4 of a food unit each, so a field of 128 units
holds about 52, and a pet fox or owl in the cell leaves a fifth (21%, under 30%; a cat when the game
has one). Before any text: a mouse (SK_MOUSE, up to 3, out at night, at its hole by day) within 3 blocks of your nearest
ripe field, and droppings (SG_DUNG pellets) round it, more with more mice. A hunter's boldness is its land's gene (a byte, 56-119) that
rises with feeding, plus what it learned of your food (up to 15 steps of 8), minus a fright of 10 for each step of a light that is new
(4 a placed torch), which wears off in 15 steps of 7 model days (28 game days: under the month Beckmann et al. 2004 found
the effect lasts), so a torch frightens at first and not long after. Nothing moves a hunter by it yet; PLAN 17 reads it:
eco_food, eco_mice, eco_bold (0-255), eco_store_near (the nearest open store within 24 blocks), eco_harm (a hunter met harm: it
forgets your food and the gene thins), eco_mousers. The home cell's gene and learning (2 B, the end of the save) are saved; every
other cell is its climate's on a load, and a save from before has no tail. TK_STORE logs a mouse coming to a store with how
many the cell holds and whether a pet is in it.

Caves and dens (LIFE.md 10, dens.c): a cave is zoned by the sky, never stored: MOUTH (open sky within 6 blocks sideways, under a roof),
ROOST (a high dark chamber with a mouth within 14 blocks), DEEP (the rest). Its life is fed from the cell above (plants x soil): none
without that food, and the share is mouth 8, roost 5, deep 2 of 8. Webs (signs.c, SG_WEB, a tier-4 field, no save data): thin pale orb wheels at a cave's mouth and in woods
(under the lowest leaf, on a trunk, low in grass), sheets and tangles in the roost and deep, more where there is more to eat, none where there is none; a small spider sits in
some, dew makes outside ones bright at dawn; walking through breaks one (its spider drops and runs) and it is rebuilt after about a day; never blocks, never harms. Shown before told: guano on a roost floor (bats), pale fungus and
pale cave crickets that hop from your light in the deep (SK_CRICKET), a blind white fish in deep cave water (fish.c, FV_BLIND). A mouth
in a wood (2 or more trees round it, warmer and a smaller mouth likelier) may be a den: bones, big prints and a dark musk stain at the
mouth first. In winter its hunter lies asleep a few blocks in (a curled shape, eyes shut); in spring it is out, hungry; summer and
autumn it is away. It is a mob only when you come within 14 blocks (den_wanted), and it wakes if you come within 2.5 blocks walking,
1.2 creeping. TK_CAVE logs a den walked up to, a den hunter met, and cave life seen. Kill a den's hunter and the meat it laid by is there (den_cache: up to 4 pieces from a cell with the usual grazers, none from a poor one; fewer when you carry plenty, as with a boar); logged as TK_WILD WA_HUNT|32.

Harm from hunters (LIFE.md 12, mobs.c hunter_harm, life.h): a hunter of 25 kg or more can hurt you only if its mass window, widened by its pack
(5 hunters the usual, 12 at most), its hunger (a spring wake, thin grazers) holds your 70 kg, and its boldness
(eco_bold) plus its hunger is high enough. A lone 50 kg fox never; a pack of five may. It comes by night only, never in the day (PLAN 14c; a woken den hunter too), and the moon does not change that (14f): about 38% of the night's hours, the same in every phase. It shows first: it watches from 22
blocks, follows at 9 with a growl, and only then closes in (3 seconds at least before a bite). A light of 4 or more at your cell drives it off
for the hour.
TK_HARM logs watched, followed, bit, driven off and held back.

Mob slots by need (LIFE.md 4.1, mobs.c mob_slot): the 8 slots go, lowest to go first, to a grazer sent to cover, a grazer out of your sight,
a grazer in it, a pet, a hunter. A new hunter (a fox, a
den's) with no slot free takes the lowest need's; a pet takes a grazer's; a guard takes a free slot or a grazer's. A mob out of sight is
taken at once (as if it had walked off); a grazer in sight is sent to cover instead: it trots away from you and its slot is given once it is
out of sight, so nothing vanishes in view. TK_SLOT logs each (taken, or sent to cover, with the need asked and the need given up).

Body heat (body.c) was cut in PLAN 19 step 4: no chill, shiver, wet clothes or breath; the cold of a land still shows in its plants, ice and animals.
The wild and the weather (mobs.c, milestone 16): in heavy rain a wild bunny or boar goes under cover (a tree's
leaves or a roof within 6 blocks) and stays there until the rain eases, as deer and hares take to trees; one fewer
comes out (build/wild). Trail TK_WILD.

Moonlight (sky.c, mobs.c, milestone 16): the real date's moon lights the night. In the week round full moon a clear
night is a step lighter (daylight 2, a lighter blue sky, only the brightest stars), and the grazers come out to graze; in the week round new moon the
night is darker, and it no longer changes any danger (PLAN 14f). Cloud hides the moon; a world with no date has no moonlight (build/moon; trail
TK_WILD marks a full and a new moon's night).

The rainbow (sky.c, milestone 16): when the rain stops where you stand while the sun is low (morning or afternoon,
under 42 degrees), a rainbow stands for 45 s opposite the sun: an arc of six colours, red outside (40-43 degrees
round the point opposite the sun), its legs down to the land, fading in and out. None at noon, after snow or while it rains (build/bow; trail
TK_SKY marks it).

Eclipses (sky.c, milestone 16): on the real dates. On a total solar eclipse's day the moon comes over the sun from an
hour and a half before noon; at noon it is night for a few minutes, stars out and the sun a black disc in a pale ring,
and the dark's creatures with it; on an annular one's day the noon is a ring of fire in a dimmed day. On a total
lunar eclipse's night the moon turns copper round midnight and gives no light (build/eclipse; trail TK_SKY).

The northern lights (sky.c, milestone 16): far toward a pole, on clear dark nights, green curtains with pink tops stand
over the poleward sky and shimmer: a night in three at the auroral oval (about 65 degrees), rarer toward the middle
latitudes, never at the start's (build/aurora; trail TK_SKY). A reason to travel north.

The living land (eco.c, ECOLOGY.md): the land is cells of 32x32 blocks, each holding plants, litter, fungus,
nutrient and two kinds each of grazers and hunters (a count and a body mass, 0.1 to 500 kg on a log scale). The 3x3
cells round you live by build/eco's rules a model day each 4/15 of a game day (a model year is the world's): plants
grow with warmth, rain, season and nutrient; grazers eat them and breed mostly in spring; hunters eat grazers near
a fit size by the hunter's mass (Carbone); like kinds compete; a body's pace goes as M^-1/4 (Brown); each land has a
best size, bigger in the cold (Bergmann) and in dry open land (Jarman-Bell), and a kind off it dies faster; deaths
feed litter, fungi turn it to nutrient; a share moves to the next cells; a trait climbs its fitness slope; two close
kinds merge, and an empty slot is refilled by a slightly different one. A far cell is its climate's settled year
(eco_year.h, made by build/eco), set back by a fire there and growing back; a cell you leave is kept as you left it
and fades back to that (two-thirds in 17 game days; 8 are kept, not saved: a loaded world's cells are their
climate's, except the home cell's boldness, below). How many grazers and owls are out near you is
the cell's count (128 the land's usual): up to twice as many where they are many; a boar you kill is one fewer there,
and the cell grows back (build/life: 13 checks; the live cell 0.97x its settled year, the grazers swing 68% round
their mean in a year, size against cold r 0.90, a hunted cell back to 80% in 12 model days, 260 B of RAM, 15 us a
model day). How many groups of grazers are out near you comes from a sighting model (ALIVE.md step 9): about 2 at
dawn where they are usual (so 0.69 in sight, an open grassland's 50% at dawn), all out from dawn to 2.5 hours after
and from 2.5 hours before dusk, an eighth of that from 4.5 hours after dawn to then (crepuscular), winter 0.7, by
the moon at night; the count is rounded by dice, so it averages the model. They come out 12-24 blocks off on grass or
snow and go beyond 26; more out than the hour holds, one off to the side, behind or far goes to rest in cover. None
come out while you are in a cave.
Each wild grazer is one of its cell's two kinds, drawn by their heads (a cell's count is biomass, so heads are it over
the mass: the smaller kind is met three times in four), and its mass is its gene. Every wild
one shares one skeleton (body, head, ears, legs, tail; kinds.c) and the land sets its body plan, as what that land's
wild ones evolved into (build/bodies: each land's three roles evolve from one ancestor under selection, competition
and migration; the table eco_plans.h): the smaller kind is a BUNNY (long ears, hops) or, where the winter is long, a
MARMOT (a low round digger that sleeps it out); the bigger a GAZELLE on open grass and above the tree line (long legs,
horns, outruns a fox), a DEER in a half-open wood (a neck held up), a BOAR in a wet wood (low, a ridge, roots); a
hunter is a FOX in the open, or a WILDCAT under cover (tabby, a long tail; it creeps to 2 blocks unseen, as a
grazer sees it only 1.5 off, then a rush under a second). A land holds the two strongest branches its evolution left
for each role (eco_plans.h's eco_kinds: each one's trait and the second's share, about 4 in 10), so a wet wood has
deer and boar, a mild one foxes and wildcats; which one a wild one is comes from its gene and land, a little off its
branch's mean. The share moves where the player changes a place: hunters all taken, the small grazers turn
toward diggers; a wood cut, its wildcats give way to foxes; a born one keeps its kind, and a place left goes back to
its land's mix as its counts do (eco.c eco_body). How far its trait sits into its plan sets its build: a hopper's ears, a marmot's last ear, a runner's
legs, a deer's neck, a boar's depth, a fox's legs, a wildcat's lowness and tail; no two lands' wild ones are quite
alike. The plan's name is what the screen calls it. Seven plans read apart by outline alone (build/kinds: any two
plans 8+ texels apart, every animal met nearest its own plan's shapes, its steps too). Its body and coat are painted from the gene
and its birthplace (kinds.c), by the rules real animals follow: as long as its mass (nose to tail 0.35 M^1/3: a
1.5 kg hare 0.4 blocks, a 100 kg deer 1.6), which follows the cold (Bergmann); shorter ears and legs in the cold (Allen); darker where wet, paler where dry (Gloger); the coat of its
ground, sand to loam to forest floor, greyer in the cold, and a hopper white in a cold land's winter (moulting by day
length); a light belly (countershading); eyes to the side; a shaggy coat on a big rooter of the cold. A pet's coat is
patched with white (domestication) and its gene comes from its name, as the save has no room for one. Every gene and
land has at most 16x16 texels (two to a byte), with a step and a blink. A big one is drawn at the world's 8 texels a
block (a 100 kg deer 13 texels long), its head, depth, legs and neck kept in its plan's proportion; a small one stays
at its plan's least (up to 20 a block, or it would not read). A stag (odd gene) carries antlers by the year: none in
March, growing in velvet (its coat's colour) to August, hard bone after, bigger the bigger the deer; with the seasons
off, hard all year. A runner's horns are longer the bigger it is. A stalker's coat follows its cover: plain at the
open end of its plan, a tabby's stripes deeper in, a big cat's rosettes (build/kinds: 72 checks; `build/kinds FILE.ppm
PLANS.ppm LANDS.ppm` draws them by land, plan, a stag's year and cats from the open to cover). The trail logs each wild one that comes within 4 blocks,
its size and body plan (TK_WILD, WA_MET). The cell's hunters walk too: a fox comes out where they are, one at a time, most at
dusk (at the usual count about one in 5 minutes there), with its gene and its land's look (rufous where mild, sand
where dry, grey in the cold, white in a cold winter, big ears where warm, a bushier brush in the cold). It stalks the
nearest grazer it can take, slow while far, then a 4 s dash; a grazer runs from a fox 2.5 blocks off. Fed, it rests a minute. It
keeps 7 blocks from you, so a hunted bunny that runs to you is safe; it takes no food from a hand. A fox you kill is
one fewer hunter in its cell, so its grazers grow there (build/hunt: 8 checks; the trail logs each dash, caught or
not, WA_HUNT). Each one's call comes from its body and land the same way: the bigger, the lower (a call's pitch
falls with mass, f ~ M^-0.4), a young one's higher; where it was born wet and closed (forest) lower and purer, dry and
open higher and buzzier (the acoustic adaptation). The hopper squeaks, the rooter grunts, the fox barks, at night,
most in winter (build/kinds: 5 voice checks a kind, through the sound itself; build/sound: each call in its band from
forest to open, smallest young to biggest). At night an owl hoots from a tree near you, more often where the hunters are many (build/wild; trail
TK_WILD when the grazers' level where you are turns). A bunny or boar within 10 blocks of a fire runs from it at a run; over a burn (bare earth round the tree) the owl is silent, and no grazer comes onto the burn until its grass is back (build/chain: a boar 4 blocks downwind ran 9.9 blocks in 3 s, 0.0 with no fire; 18 grazers came, 1 onto the burn where its grass had come back; after the regrowth 9 of 23 onto it).

No fixed species (kinds.c, build/fauna): what a wild one is and does follows from its mass, as the land evolved it,
by the scaling rules of real animals; nothing is a set species. Its body plan is its land's (above), and the grazer
type is its size: under 7 kg a small one (hops or digs, hides in a warren), over it a big one (runs, browses or roots).
Its top speed rises with mass and falls again past about 100 kg (Hirt 2017: 1 kg 0.44, 10 kg 0.80, 60 kg 1.08 of a
30 kg one's). It runs from you from further off the bigger it is (M^0.13, Stankowich 2008: 1 kg at 5 blocks, 60 kg at
9), for longer (M^0.2) and takes more blows to fell (M^1/4: 10 kg 8, 100 kg 14). A hunter under 21 kg takes prey at
most half its mass, a bigger one up to twice it, and a young or old one counts as a quarter of its mass (Carbone
1999): a 5 kg one takes a 2 kg grazer and a 4 kg one's young, never the grown 4 kg one. A big grazer of dry open
land keeps in a herd (Jarman 1974: 60 kg on open grass 4 together, in a wet wood alone); a small one alone. A hunter
is called by what it is: under 2 kg a WEASEL, over 21 kg a WOLF (open) or a BIG CAT (cover), between them its plan's
FOX or WILDCAT. Over one world: grazers 0.33 to 123 kg, hunters 1.4 to 88 kg, 17 kinds (plan by mass decade), mass
against cold r 0.83 (build/fauna: 22 checks; `build/fauna DIR` draws wild ones of 0.5 to 100 kg side by side). The
trail logs each herd that comes out (TK_HERD).

The birds of the place (audio.c chorus, ALIVE.md step 2): each 64-block patch has three birds of its land, each in its
own pitch band, as real species share the air by band (Krause): a wet wood's sweeping songbird, trill, woodpecker's
drum, low flute (a blackbird's band) and dove; a plain's flute, lark, dove, sweeper and crow; the cold's fee-bee tit,
drum, crow and trill; a dry land's lark, crow and dove. How often they sing follows a real day: a dawn chorus three
times the morning's (the birds joining one by one before sunrise), falling to a quiet noon, a lift to sunset, none at
night; a weak peak near an equator, where birds sing all day. Most in spring (the breeding season), as many as the
place's plants hold (eco_plants), a quarter in rain, none in heavy snow, half in frost; a woodland bird needs trees (as
many as the land's tree share), so a bare plain hears its lark and crow but no woodpecker. A bird sings from a crown
near you (its top) or, a bird of the open, from over the land. At most 40 songs a minute (a real dawn about 42). A
cricket sings only on a night of 13 C or more (real field crickets fall silent under it), chirping faster as it warms
(Dolbear's law: 1 chirp a second at 13 C, 3 at 30 C). build/walk: at dawn, noon, dusk and night in each land the birds
heard match the place's rate (none lost for want of a perch), dawn 2.5 times noon or more, more at dusk than noon,
none at night, each land with songs of its own; a wet wood's dawn 20-45 a minute at a mild spot, a dry land's half a
plain's or less; crickets on an 18 C summer night (12 a minute), none on a cold one. build/sound: each song in the
ambience's loudness, two birds of one place a band apart.

Small life seen (small.c, ALIVE.md step 3): up to 6 small lives round you at once (10 slots, 4 kept for the kinds below), drawn from the place and never
saved (no RAM per bird past the 6 slots). The birds are the chorus's own: as many sit within 26 blocks as the place's
song rate holds (a quarter of it, at most 3), on a crown, on a trunk's side facing you, or on open ground, each in its
song's way of life (robin, blackbird, wren, dove, woodpecker, lark, crow, tit), its body made by its land (kinds.c
bird_body): heavier in the cold (Bergmann), longer pointed wings in open, cold land and short round ones in a wood,
darker where wet and paler where warm or bitter cold (Gloger), tinted olive in a wood and buff in the open, each bird a
little its own; a robin is a tenth of a block, a crow four tenths. Others pass over, coming your way. A bird
flies up as you come within 10 blocks , with a wing sound, and most fly
off; half circle and land again a little further on. At dusk they go to roost. Butterflies flutter over flowers in the
day from 13 C (17 under cloud), never in rain; fireflies flash over grass in a warm wet or plain land's early summer
evenings (14 C or more), three to a slot, a flash every 2 s in the warm to 7 s in the cool (3 s at 15 C).
A land's butterflies keep two colours of its own, darker the colder. build/walk: no bird sits within 9.5 blocks of you,
small life in view 16% of a plain's spring morning (birds more than in the cold), 14-24% of a summer day with
butterflies 11-18%, fireflies 3-16% of a summer evening and none in winter, flights on the trail (TK_SMALL).
Four more slots (LIFE.md step 3) hold the kinds still to come: frog, bat, dragonfly, heron and mouse, each with
the medium it lives in (soil, ground, water or air) in its look. Their pictures and bodies are built (kinds.c
small_body: a frog 25 g olive-brown with a gold eye, two eyes only in water; a bat 8 g with scalloped wings; a
dragonfly 1 g blue or green with pale wings; a heron 1.5 kg tall and grey with a dark crown; a mouse 20 g the colour
of its ground; frog and mouse darker in the cold), drawn at least 0.16 of a block (a dragonfly 0.12) with a shadow
under a ground kind. Nothing puts one in the world yet (LIFE.md steps 6-9). build/fauna: each tells apart from the
others at game size (15-18 of 18 by nearest look) and stands out from its ground (contrast 0.15-0.37).

Wary grazers (mobs.c wary, ALIVE.md step 4): a wild bunny or boar looks up and watches you from twice its flight
distance and runs at it: 6 blocks for a bunny and 8 for a boar at a walk, half when you stand or creep, more when you
run; with a food it likes in your hand it lets you come. One running starts the others within
10 blocks, and a boar's call goes with it; birds flying up make the grazers near them look up, and a running grazer
flushes the birds. Birds scold a fox they see (a harsh chatter, SFX_SCOLD) and fly; grazers within 14 blocks of the
scold stay watchful for a while and run from a fox 2.5 times further (a bunny 6 blocks from it, not 2). build/hunt
checks each distance, build/walk counts the reactions on a walk (trail TK_SMALL 3).

Signs of life (signs.c, ALIVE.md step 5): the ground round you shows what lived there, more often than the animals
themselves, from the living land and nothing stored: each 2x2 square within 12 blocks holds at most one sign. Dung
as many as the cell's grazers and as long as it lasts (half again in the dry, half in the wet): a big kind's a heap,
a small one's pellets; a fox's pale scat on a raised spot; a line of prints in snow or soaked ground; a warren's dark
holes at the foot of a slope where the small grazers live; a nest under a crown. Where a fox caught something its fur
lies for two days and a crow comes to it after 45 game minutes. Walking by one puts it on the trail (TK_SIGN).
build/walk checks signs outnumber the animals in view, dung as the grazers and the dry make it (1 in 49 square
metres where both are usual), prints in a winter's snow; build/hunt the kill, the crow and the fur gone.

The floor from the cells (climate.c cover, build/floor): the open ground's flowers and young trees go with the cell's
plants (half the plants, no flowers; twice, twice the flowers), and a land grazed below three quarters of its plants
goes bare in patches (a fifth to a third of the open ground at half). Under a crown, where the cell's fungus is thick,
the ground not frozen and not dry, mushrooms come up: three times as many in autumn, twice after rain, none in a dry
spell or where the fungus is thin, and never in the open. A wood's are mostly its own kind: the red fly agaric under
the cold's conifers, the yellow chanterelle in a wet wood, the brown bolete elsewhere; a quarter are the white field
mushroom. Picked, a mushroom is food (2); the red one gives nothing. The floor is laid when a column is made, so a
place's mushrooms change as the world round you is remade, not under your eyes. A mushroom is a flower block on a column
marked dead, drawn as its second picture (no new block, 8 B). The trail logs walking onto a land grazed bare and a wood
in fruit (TK_LIFE).

Thorn scrub (climate.c scrub_at, ALIVE.md step 6): the open ground holds islands of low bushes (leaves, 1-2 high, 2.5-4
blocks across), as many as the cell's plants let grow: a land grazed to half its plants is a lawn with a few thorn
islands (2-8% of the open ground), a land as it is a mosaic (8-22%), a land left to twice its plants a thicket (35% or
more), as grazed pastures and abandoned ones are. Young trees come up inside the scrub, where the thorns keep the
grazers off (grazed: 3 in the scrub for 1 in the open), so a wood spreads from its thickets.
In summer butterflies come to the bushes as to flowers (bramble, hawthorn). Walking beside one is on the trail
(TK_LIFE, a thicket). Nothing stored: a hash on an 8-block grid and the cell's plants.

Plants from their place (world.h plant_form, climate.c plant_class, ALIVE.md step 7f): a wild plant's form is not a
fixed set but one rule from where it stands, along the two axes real plants vary on (size, and cheap soft leaves
against costly tough ones: Díaz 2016) and their life form (Raunkiær): reeds where the ground is wet to the water's
edge, ferns in a wood's wet shade (grass in a dry wood's), cushions in the cold and high up, spiny round cactus on dry
land's sand and in the dry plains, tall knee-high grass in patches about 4 blocks across on open plains and wet
meadows, and herbs between them. Only the herbs flower: a herb in spring and summer shows its petals (the flower
block's colour), in autumn and winter it is leaves; where the grass leaves room the herbs flower twice as thick, so a
meadow keeps its flowers. The class is the place's lasting climate (its zone at the 8x8 tile's centre), not the
weather, so a patch does not turn as it rains. How many stand goes with the cell's plants (half the plants, about
three quarters as many; grazed to half, the grass about half: the model 0.37, build/flora 0.46). Picked: tall grass
gives a seed one time in 3, a reed or a fern nothing, a cushion or a cactus its flower. No new block: a flower block
is drawn by its place's form, its colours made by code at start and again each season. The trail logs each wild plant
picked with its form, season and height (TK_PLANT). build/flora checks the rule's shares by climate, every form in a
world, the density against the model, flowers at midsummer within a fifth of before, the grazed land, the pictures
different, and picking; `build/flora DIR` draws them.

Each plant's shape from its place (climate.c plant_shape, render_tex.c form_px, ALIVE.md 7h): no two plants of a form
need look alike, and no two lands' plants do. A plant's picture is drawn by code, texel by texel, from three numbers
its spot gives it: its height (taller the wetter and then the warmer its land, a little by water, shorter above 12
blocks over the sea, shorter where grazed, down to half as tall), its spread, and one part of its own, with its own
dice for which way it faces and small differences. Grass: more blades where it grows well, splayed from a narrow
bunch where dry, an upright sward where moist, seed heads from summer only where not grazed down. A reed: one or two
cattails with leaves. A fern: two arching fronds a side from the crown, reaching further in a wood's shade and on wet
ground. A cushion: a dome whose size is its age, a flat mat on the windswept heights, flowers pressed in its top. A
cactus: a ribbed column with arms where less dry, thicker and lower to a barrel where driest. A herb: its leaves
longer where warm and wet, its flower bigger the taller it is. The same picture is the plant's hit and its colour (a
part's column on its block's face, a grain down it), so what you aim at is what you see.

Each plant's colours from its place (climate.c leaf_tone and petal_shares, render_tex.c plant_tones, ALIVE.md 7i): a
wild plant's leaves take one of five tones, by its own dice from shares its spot sets, so a meadow is mixed but its
mix is the land's. As made; in a wood's shade a deeper, bluer green; on the world's poorest soils a pale yellow-green;
in the cold and up high a red to purple, more in spring and autumn; in dry land a waxy blue-grey (a cactus the most),
and a dry land's grass cured to a pale straw in summer and autumn. Each tone is a turned copy of the plants'
palettes made with the season's, so nothing is stored per plant. A flower block's petal colour (red, yellow, blue,
white) is chosen when the land is made, in patches with one plant in 5 on its own, from the land's pollinators:
the plains near the world's floras (white and yellow most), more blue on the cool heights where bumblebees lead,
white and yellow on the coldest ground where flies do, less white in the dry, more white and red in the warm wet.
The trail logs each picked plant's tone and petals (TK_HUE).

The farm (world.c world_tick, farm_wet; the cut rules: HISTORY.md, "Farming cut to two speeds"): a crop on farmland with
water within 4 blocks (the farmland looks dark and rich) ripens in 60 s on average (each crop has its own 40 s beat, so
40-80 s); on dry farmland (it looks pale and dusty) in 120 s (80-160). Nothing else decides it: no drought, soaked ground,
rain, season, frozen ground or tired soil, and a crop never wilts, rots or drowns; a ripe crop stays ripe. A harvest gives
the wheat and 1-2 seeds, and the flowers' and bees' extra (below) (build/farm).

Raiders (PLAN 20 step 1, mobs.c raid): at night a wild rabbit that sees 2 or more ripe crops within 10 blocks, at its own
height, hops to the nearest and bites it down one step, so it ripens again. At most 3 bites a night between them all, and
the last ripe one in sight is left: never the whole field. Being near or a fire still sends it off first. A wall keeps
them out: a wild rabbit does not hop onto a block you placed (the land's own steps it hops), so one block high is enough
if there is no gap (build/loop: a field of 8 loses more than one of 2, a walled one nothing).
Each bite leaves its marks until the next dusk, golden scraps and trodden earth under the bitten plant (signs.c
signs_raid; not saved, so a reload clears them).
The raiders change, one step for each answer that works (mobs.c raid_held 0-5, saved). A wall one high stops the
rabbits, so boars come and jump it. A wall two high stops the boars, so an owl comes and flies over it; it takes wheat in
the dark only, so a torch by the field keeps it off (light 4 or more). The morning says how many bites the field took and
whose, and each time an answer holds it says so once; the day is kept: the goodbye card shows the two newest ("DAY 3:
WALL STOPPED THE RABBITS"). The ladder ends there: after the third answer the farm is safe (build/loop: the boar
and owl rows).
Sleeping does not skip it: at waking, ripe crops near the bed are bitten unless a wall stands on all four sides.
The first night needs no farm: a new survival world has a short row of ripe wild wheat 7 to 14 blocks from the start
(flat bare ground; rough ground takes three), and at dusk a ripe field with you near and no rabbit at it draws one in
(a boar too once a wall has held; the save keeps that), never inside your wall. build/loop: bitten on the first night in 9 of 10 lands.

Water by the weather and the moon (climate.c, world.c, milestone 16): a river's reach (64 blocks) rises over its
low banks after wet days (the soil's past 3 days of rain) and falls off its shallow bed in a dry spell. The tide: on
days near new and full moon (the real date's) the sea's edge stands a block up twice a day, when the moon is over or
under you, and a block down between; at half moon it stays. Still water freezes in a cold month: rivers and lakes
under -5 C, the sea under -10 C, open again in spring. Ice new to the cold, the air within 8 C of freezing, is thin: over water it creaks under you, cracks, and after 1.5 s gives and drops you in, wet through; colder ice holds (build/chain: on cold land's river at -4.9 C it gave after 45 frames, at -11.2 C it held; trail TK_WILD WA_ICE). Springs come out of moist hills where the slope falls, one
place in 64 such; a dry year's none (build/water). Signs: the water itself, the ice, the shore.

The air (climate.c, render.c, milestone 16): fog by TerraFirmaCraft's rule, on land that is not a desert, one
morning in ten (three in ten after soaking days: wet ground breathes it out), from 4 o'clock to noon, thickest from 6
to 10, where you stand in a valley or by low water, never while it rains. It comes in and lifts over a minute; the
view's fog comes up to 2.5x nearer and the sky goes white (build/air; trail TK_WEATHER marks a thick fog). The wind
is seen in the rain and snow, which fall in the world leaning downwind, and in a fire's smoke. The day's sun
colours the fog it shines through (render.c cam.fogs, the sun's scatter, iq's analytic fog): the deeper samples
carry a byte of how much a ray runs toward the sun, and past half the view where the ray points within 30 degrees
of the sun the fog fades toward its warm colour instead — hardest at dawn and dusk, six in twelve of the sky's
tint's rise by the sun's own height, gone at noon, under water, in a cave, or on the map. The colour costs no RAM
(one byte on a sample the memory already holds), and the frame +0.8% on the average, +2.2% on the worst
(QEMU, 600 frames).
Deep water mirrors the sky (render.c shade and tinted): a top face with water four blocks down or more takes the
sky's own colour of the row its flat reflection looks at, more the further across it you look and little looking
steeply down (Schlick's Fresnel), thinned by the fog like the water itself; the low sun's streak, a gold (cam.sunc,
warmer the lower the sun) in a 10-degree cone round its mirror, hardest in the heart of it. A wave's texel
wobbles the strength so the ripple stays. Shallows keep the bed's colour, and under water, in a cave, or on the
map nothing changes. It costs no RAM (the reflection rides in the sample's `under`, free on deep water) and the
frame +0.6% on the average, +1.2% on the worst (QEMU, 600 frames: 9.59M, 21.26M).

By day a face is lit by the half-sky it looks at (render.c cam.hemi, color): a top takes a little sky blue,
a side the warm of the lit ground and a bottom the most (ground bounce), all fading as the face's own light
rises, so a shaded side is no longer a flat grey of the same hue. None in caves, maps, under water or by night.

Fights: an attack charges (a bar under the cross); one too soon does less (damage x 0.2 + 0.8 c²), and holding
the button swings at full charge. A swing at nothing is a miss and starts the charge over too, so the bar shows it. Sword 0.6 s for 5 / 7 / 10 (wood, stone, iron), axe 1 s for 7 / 10 / 14,
pickaxe 0.8 s, hand 0.27 s for 1 (items.c). Each sword tier saves a hit on a 20-hp beast (4, 3, 2 hits).
No creature is sent at you (LIFE.md 13-16): every danger is one of the land's hunters, by its mass, hunger, pack and boldness. So a bed sleeps you to the morning unless hungry hunters are on you (the HUD's danger box: HUNTERS ARE WATCHING); the giant tree's owl hoots at a hunter that could take you; the desert's sun stone is a light that needs no fuel (the shy keep off a light, as from a torch); the goal DEFEAT 5 HUNTERS counts hunters you killed (each leaves its cell's grazers more room). A hunter's bite is logged as its own cause (HC_BITE, build/report).
Iron is the top tier on purpose: past it the night does not soften (a hunter reads your light, not your sword), and the hunters are the cell's own (their hp by their mass):
the night is won at the mouths, so what grows next is lights, not the sword.

## Life is one model (LIFE.md)
A plant, a fungus and an animal are one thing: a point in seven numbers (mass, source, medium, hour, group, life, boldness), each set by the place
and a dice roll (life.h, kinds.c, eco.c). Only the source differs (sun, dead, living). There is no list of creatures with their own rules.
- **The food web is not a table.** A kind eats another when the other's mass is inside its prey window (about 1.5 decades under its own on land, more in
  water, widened by its group) and they meet in the same medium and hour (build/eco proves the web holds: connectance 0.05-0.30, nothing gone for good).
- **Four render tiers, by what you can do with it** (not by what it is): the **mob slot** (a body you fight, feed, tame or are hurt by; 8, shared by need:
  a hunter at your food or you, a pet, a grazer in view, a grazer out of view, a raider; the lowest goes to cover), the **small slot** (moves and reacts
  but is not fought: birds, frog, bat, dragonfly, heron, mouse, otter, cave cricket, moths), the **field** (many tiny ones, a hash of square, hour and cell, 0 B:
  fish shadows, tadpoles, water striders, crayfish, worms) and the **sign** (what it left: tracks, droppings, webs, spraints). A kind may be in more than one.
- **State only where play pushes back.** The eco cell (16 B) holds big grazers, hunters, the small ones at your stores, your food and boldness; the rest is
  worked out when looked at.
- **How a hunter harms** (mobs.c hunter_harm): only one of 25 kg or more whose prey window, widened by its pack (5 usual, 12 most), its hunger (spring wake,
  thin grazers) and its boldness (what the cell inherited, what it learned of your food, less what it learned of harm), holds
  you (70 kg). It watches from 22 blocks, follows at 9 with a growl, and bites no sooner than 3 s later; a light of 4 or more at you sends it off; it comes
  in about 38% of the night's hours whatever the moon, never by day. The signs come before every bite (build/harm).
- **The night is the cells' own.** The Gloom is gone: hunters come to your food (a camp's open crops) by these rules (mobs.c, eco.c).
- **Caves and dens.** A cave's life comes from the sky above it (zones: mouth, roost, deep; dens.c): dens of the land's hunters at wood-edged mouths,
  bats and guano in a roost, pale life (cave crickets, blind white fish, spiders) deep, thin by design. A winter den sleeps, a spring one wakes hungry.
- Found by sight: the last found bits are these lives (items.c; a find is a life seen close, in front, not behind a block; no album shows them).

## Words on screen
The code keeps its old names; the screen says the plain word. One word means one thing, and `lint-ui.sh`
fails the build if an old word is on screen (words.c's name ideas may use any word).

| Code (files, types) | On screen |
|---|---|
| iron ingot, smelt, spawn, respawn, loot | IRON BAR, MELT, THE START, WAKE UP, OPEN |

## Screens
Entering a world from a menu and leaving it to the title use one animation: the whole screen (panel, logo, HUD) and the sound fade out over 6 frames, a small square of world round you is made under the black (5 blocks out, about 23M instructions), the sound queue topped up first, then it all comes back over 10 frames. The first save and the settings write of a new world wait for the fade-in's middle (a flash erase stops the chip ~45 ms). The world then grows outward ring by ring on the second core while the fade-in plays (the eyes adjusting): the renderer stops its rays at the edge of what is made, the unmade edge reads as a wall, and the window is whole in about 95 frames; walking is held until then and the window then catches up a row a step. Fog hides the unmade edge: the fog's end is the made square's edge and opens with it, then over about 35 frames to the far view's, so the world is not seen to grow. A new world's start place is searched in pieces (400 height reads a frame) while the screen is black, so no frame stalls more than about 100 ms (the one that makes the 5-block square); the fog end moves every frame in quarter blocks (no steps).
All UI goes through the component library (kit.h, src/UI.md). Screens are in menus*.c. The pause menu is RESUME, PLACES (a list of places to go: marks, bases, the start, the way back), SETTINGS and SAVE. Every menu action has a button; menus never need the mouse.
## Measured
- **diary.c**: what each visit was. **tally.c**: what with, counted. **trail.c**: in what order (`TK_*`).
  `build/report` reads them (`--tally`, `--trail`; `--hex` for the Pico's USB dump). Every new feature gets a hook.

- **Far view (render.c far_trace, world.c far_step; LK_FAR)**: the world no longer ends in sky 20 blocks out. A grid of 28 x 28 cells, one per 4 x 4 blocks round the player (784 B: height, and a kind: grass, sand, snow, dry, cold, lush), is made from the terrain's own formula (no stored blocks), a ring that moves a row or column as you cross a 4-block line and fills 6 cells a frame in the update. A ray that leaves the made window without a hit walks the grid (a DDA, a cell a step; out at once when it climbs above the highest ground) to 56 blocks, and where it meets ground paints that kind's flat colour, lit by the sun and ambient, in the fog: fog now ends at 56 blocks (it starts where it did), so there is no seam but a haze. No trees or blocks in it, by design. The fog end follows it (20 blocks while it is off or filling, 56 when on, a block per 2 frames), so the made edge is never a line against sky. The governor lowers lighting levels first and drops it only when the frame cannot fit at the floor (20 frames), back after 30; while off the update spends nothing on it. `-DLK_FAR=0` and the governor's off state draw today's picture. Measured: build/chunk (every scene has frames that end rays on far ground, the grid is full), build/prof, `./scenes.sh --check`. On the Pico model it is on in 91-98% of scene frames; a real board decides. Since 2026-10-28 the far view reads as land, not flat slabs: a far top is rock only on a slope (a way up and a way down of `FAR_ROCK` or more; sand's hue for sandstone, else stone), and a lush or grass cell may hold a tree crown from a hash of the cell (`LK_FAR_RICH`, 0.1% of a frame, no RAM). Open-day haze closes late and fast (`LK_FOG_AERIAL`: 0.19 at 20 blocks, 0.28 at 30, 0.56 at 45, whole at 56). Textures past 8 blocks read the mean of 2x2 texels (`LK_MIP_T`; the far mip reads two diagonal texels) so they do not sparkle in motion. The outer band of the screen (`LK_FOVEA_R` 30) fills a coarse cell from its corners where four hits have alike depth, except water and swaying plants (`LK_FOVEA_PATCH`): the eye sees little at the edge, and the fill is steady frame to frame (build/flicker: 0.32% of outer pixel-steps shimmer in a 1-degree turn, bound 0.5%). It saves 4 to 11% of drawing instructions in walk, turn and tree. Not yet clean on the Pico model: `make scenes-lk` shows title 1 in 2000 and walkguide 2 in 380 frames over 33.3 ms (master 0 and 0), each under 1 ms over; see HISTORY.md. A centre patch (`LK_FINE`, off by default: on the real board it showed teeth on outlines and only a 5 mm box, HISTORY "A sharp centre patch"; 32 px wide round the crosshair when on) is drawn at one ray per pixel instead of one per 2 x 2, so the place you look at is the sharpest; the governor spends detail by region (`LK_FINE_GOV`): the patch keeps its own resolution step while the rest of the picture coarsens, and a frame that would not fit with the patch drops it for 45 frames before the outer band goes to its coarsest level. It is on in 58-100% of scene frames on the Pico model (still 76%, walk 58%, turn and tree 100%, night 76%), costs 0.3 to 0.7 M instructions a frame at the median and holds the worst p95 at 7.14 M (limit 7.35).
- **Second far ring (LK_FAR2; world.c far2_step, render.c far_trace)**: past the first grid a ray goes on over a second one of 28 x 28 cells, 16 x 16 blocks each (784 B more), so land shows to 224 blocks, not 56. It fills up to 3 cells a frame, only when the first ring has nothing to do, so it is whole about 460 frames after a world starts; the fog then opens a block a frame. Past the end of the fog a ray is sky (land there would cut the rainbow's legs). No tree crowns in it. `-DLK_FAR2=0` gives the view to 56 blocks.

## Budgets (now)
| | Used | Limit | Checked by |
|---|---|---|---|
| RAM | 321,114 B | 409,600 B | every game build (`--ram-check`) |
| World save slot | 3,836 B | 3,840 B (one flash sector) | save.c, `build/oldprofile` |
| Block edits per world | in flash, by region (32 x 32 columns) | free flash; 4,096 changes in RAM at once (24 KB), the rest streamed | `build/bigbuild` (100,000 changes, power cuts, full flash), `build/power` |
| Frame | real Pico 2 (2026-11-11, bench, full detail, no governor): avg 28.9 ms, worst 41.2 ms, 7.5% of frames over 33.3 ms (band: 1%); QEMU estimate: `make cpu-lk` | 33.3 ms | over |

## World memory (block changes)
- Every block you change is kept in flash, one list per region (32 x 32 columns); RAM holds only the regions near you (at most 4,096 changes: kept kinds, the dirty ones and plain blocks up to 2,944) and the changes not saved yet (at most 1,024). A region with more than that is read from flash as its columns are made. The autosave writes one part of a region (one flash sector, whatever the region's size) a second until all are written, at most 32 s after a change.
- A solid block aimed so that it would trap you (your own cell, a doorway you stand in): the hand swings, the no-sound plays, the toast says THAT BLOCK WOULD TRAP YOU, and the trail keeps a TK_NOPLACE with the item. Before, nothing happened and the 50-bot stand-in stood 60 tries at a trunk.
- A full flash: the block is not placed and the toast says WORLD MEMORY FULL. Nothing already placed is lost.
- A power cut: each region is all new or all old. The bag and the regions are written separately, so a cut can mix them for at most 32 s: a block placed but the bag not saved (the item comes back, a duplicate), or a block gone and its item not yet in the bag (lost). A generation number in both would close this but costs a flash write in every region and a slot read before every load; not worth it for a loss of one item in 32 s.
- No limit in view: a city of 50,000 changes shows and is saved. Known gaps: a clean save of a 12,000-change region writes 29 sectors (about 1.2 s, a stall); the title screen's home picker sees only what the table holds.

## Open
- **Climate (climate.c, milestone 14)**: a land's zone is set by geography, as a real one (and moves only with the ages, below): latitude bands along z (2048 blocks equator to equator; a start at a middle latitude), the circulation's wet equator, dry belt, wet middle and dry pole, colder higher up, wetter by the sea, a rain shadow past a range (winds by latitude), warmer slopes facing the equator. Zones: desert, cold, forest, plains (build/climate: shares, belts, altitude, shadow, reach). A zone's edge on the ground is a belt, not a line: near the climate's line the next zone's ground comes in patches about 8 blocks across and single columns, the more the further over, so sand thins into grass over 10-40 blocks (wider where the climate changes slowly) and the snow line breaks into patches; trees stand on a desert's rim's sand, dunes only in the desert's climate, over its rim's grass too, which shows in their hollows (build/climate: about 3 changes of ground for each crossing of the line, a quarter of the ground within 8 blocks the other side's, as much sand as before). What grows on it moves with the world's own year, on game days so it is seen in play: a year is 32 game days (a season 8), begun in the real date's season when the world is made (a reload keeps the world's own, the night sky stays the real date's); the snow line comes down in winter, flowers come with warmth and rain, a desert blooms in a wet year (a 160-game-day cycle, five years as the real one), young trees at a forest's edge; a town's land is tended (more flowers, young trees), a nest's land dies to bare dirt; both grow over the town's first season (8 days, a dawn at a time): the green from 4 blocks round the beacon out to 20, each nest's bare ground from 2 to 5 (an older save's towns and the regions' are grown; the trail logs a town's land grown, TK_LIFE). The far side of an equator has the other season. The year's swing of warmth is Earth's by latitude (half the year's range about 1 C at an equator, 9 at 40 degrees, 15 at 60, 17 near a pole), wider inland than by the sea (Dublin's +-5 against inland Asia's +-18), so a middle latitude's coast has a mild winter and its inland a frozen one (rivers, lakes and the soil freeze there; the start's land freezes under a quarter as much as a cold land's; build/seasons: the swing by latitude, a third or more of the middle latitudes with all four seasons; build/water). The season the land wears (grass and leaves, the music, a photo's) is not the calendar's but the place's own, from its warmth now, by the thermal seasons weather services count (SMHI): winter under 0 C, summer from 10 C, between them spring while the year warms the place and autumn while it cools it, the line crossed only a degree and a half past it (climate.c season_at). It reads the land's warmth, not the column's: the temperature on a 64-block grid blended between its corners, each corner's height the land's round it, so a knoll or a slope under your feet does not turn the whole view; the season moves only as you walk into a warmer or colder land (build/seasons: walking, it never turns and back within 32 blocks; about one change a 1,000 blocks). So a warm lowland stays green through the calendar's autumn, a cold or high land is in winter while the calendar says autumn, and the far side of an equator wears the other season. It is one season for the view, the one where you stand, so it changes as you walk from one land into another (a season for each column would need RAM the board does not have). The trail logs each change with the calendar's season beside it (TK_LEAF); build/seasons checks the rule, the belts (the equator's lowland in summer 97%, most places near a pole have a winter, the start's year 10 days of spring, 12 of summer, 10 of autumn, none of winter), the hemispheres, the order (never backwards, no flicker on the line) and in play (a warm land's tree green and a cooling one's autumn on the same calendar day). Measured: the trail logs each zone walked into, with snow underfoot and the season (TK_ZONE); build/climate checks the year (more snow in winter, the other way past an equator, fewer flowers in winter, a desert blooms in wet years only). Weather: fronts about 128 blocks across drift on the latitude's wind, so rain is seen coming; more on wet land, seldom on a desert, snow where it is cold now; the first day is clear. Rain falls only from a cloud you see, as in real life: clouds drift in the sky (a layer at height 100, on the same wind as the fronts) and a front is its cloud first: a grey bank comes over before its rain, thickest and darkest where it rains (the sky all grey cloud then), its edge thinning; fair weather has small white cumulus, more over wet land (the land's water rising into them), never thick enough to rain; a cloud's shadow darkens the sunlit ground under it as it passes (about a quarter darker; build/climate: rain never falls from a thin cloud, cloud that hides the sun over 34% of the land's hours, a rain's cloud overhead an hour before it in 9 of 10 starts; build/whole: under rain the sky's colour is a tenth of a clear sky's, a shadow's ground 73% as bright). Clouds come in the ten real kinds, and the kind changes with the weather, the land and the hour, never fixed: ahead of a front its cloud comes as the real warm front's, high wisps (cirrus) or ripples (cirrocumulus) first, then a white veil (cirrostratus, with a 22-degree ring round the sun or a bright moon), a grey sheet that dims the sun (altostratus), then the dark rain cloud (nimbostratus), or on warm land in the afternoon a thunderhead (cumulonimbus) instead; in fair weather puffs of cumulus grow with the day's heat, grey lumps (stratocumulus) at dusk, night and in the cold, a low grey sheet (stratus) at dawn over wet land, and patches of altocumulus on a field of their own. Each kind has its own look (cover, grey and texture: strands, grains, veil, rolls, sheet, puffs) and one fades into the next across the sky; the map is made again each half hour, each patch turning at its own time (build/climate: rain only from nimbostratus or a thunderhead; an hour before rain altostratus or thicker 71%, a veil or thicker 84%; cumulus afternoon over morning over night; stratus only at dawn, thunderheads only where warm; every kind 1.5% of hours or more, 9 in 10 places see 8 kinds or more in 60 days). The trail logs each change of the kind overhead (TK_SKY). Under a front in the open the sky greys, rain or snow falls in the world, as Minecraft's: drops (two to a block column within 8 blocks, as many as the front is heavy) come down from 12 blocks over you, slanted by the wind, and each one that reaches the ground splashes on the top of what is under it; they are seen only where no solid block is between them and your eye, so a hill or a roof hides the ones behind it and you see them falling outside from under a roof (in a cave none); rain sounds (snow hushes the birds). Under a cloud's shadow a torch fills the shade back in (3 in 4 of its light added, up to full day), so a lit spot stays bright under a passing cloud. The trail logs each change of weather (clear, rain, snow, or a front's cloud overhead with no rain yet) and whether under cover (TK_WEATHER); build/climate checks it (wet 6-22% of the time on land, a desert a quarter of a forest's or less, a spell 2-8 game hours, fronts come from upwind); build/keeps checks a town's land greener and its nests' land bare, only round the beacon the day it is founded and all of it a season on. Open: whether the change is noticed, and rain's cost on the board (the view redraws every frame while it falls, as when walking), are unplayed.
- **Plants (climate.c, milestone 16 step 8)**: under a tree's crown the grass thins, as on a real wood's floor, where a closed canopy lets through a tenth of the light or less: a quarter of the ground under a crown is bare soil, half under a thick one, in patches; no flowers and no young trees grow there (they come at the wood's sunny edge, so a forest grows outward). build/plants: 39% of the ground under crowns bare, none with a flower, against 2% in the open with its flowers. A field left goes wild: back after world years away, the player's bare soil has grassed over and then young trees come up on about one cell in 6, 1.5% a year in plains and 4% in a forest's climate after the grass's first year, so a field left 10 years in a forest's climate is a young wood, as an old field's succession runs (build/plants: 153 young trees on 3,906 cells left 10 years, the model 140, none after one; trail TK_WILD). Bees: flowers within 4 blocks of a field give it a tenth more wheat (1 harvest in 8 gives one more), as a wildflower strip by real wheat does through the insects it keeps; shown first as bees, gold motes over a field's flowers by a warm day (from about 6 C, not in the rain), none over flowers with no field by them (build/plants: 440 wheat from 400 harvests by flowers against 400 without, a bee in view a third of the time; trail TK_CROP marks a harvest by flowers and the bees' extra). Not built: mushrooms in wet dark places (no block for them yet).
- **The long chains (milestone 16, WORLD.md section 6)**: each link of three chains is a step of play or of the world, checked end to end in the game by build/chain: a drought's dry grass, lightning, the fire on the wind, smoke, the animals' flight, the bare burn, the grass, the grazers and owls back; winter's river ice, crossed, slippery, thin near the thaw, the night's cold, a fire and a roof; the full moon's light, one Gloom fewer, the grazers out.
- **Lightning and thunder (storm.c, milestone 16 step 4)**: a bolt comes only out of a thunderhead (cumulonimbus), twice a second a place in the sky 40 m to 9 km away is tried (a block is a metre) and a cell flashes about every 10 s. You see it at once: 1 to 4 strokes a tenth of a second apart, bright within 500 m and fainter with distance (15 of 255 at 8 km), a third through a roof, none in a cave; it lifts the daylight and bleaches the sky. You hear it late, 3 s a kilometre (340 m/s), lower and softer the further off, and a far one comes in two parts (the channel is long). A bolt inside the window strikes the tallest thing within 5 blocks, a conductor (metal, water) counting as higher, you too if you stand highest in the open (a direct hit takes 16 of 20, and one time in four the heart stops: real strikes kill 10 to 30 in 100); beside it the ground current falls with the square of the distance (40 at the mark, 20 at 2 blocks, 12 at 3, 4 at 6, 1 at 9, none at 14), in water it reaches 20. The same current shocks every animal on the ground: a wild one within 3 blocks dies of it, one further is shaken, a pet is stunned and never killed. A struck log is blasted off its trunk (the sap boils; planks too) and the splinters light what is beside it; a struck rock cracks to cobble, cobble to gravel; green grass is scorched to dirt, but grass in a drought (the soil as dry as wilts a crop) catches like a plant. What burns catches by its own heat, the rain and a wet year against it (leaves 30 of 40 dry, 9 of 40 in a downpour); a fire is a lit block that spreads to what burns (up best, with the wind at twice the odds, against it at half; over grass a step up or down), goes out in a downpour, puffs smoke that leans downwind, and leaves the material's ash; burnt grass is bare earth that the grass takes back from its edge in about a game day (build/chain: a bolt on a dry field burns 436 of 2,025 blocks, 396 downwind of the strike against 32 upwind, the green field 0; 90% green again in 1.2 game days); sand struck fuses to glass. build/storm checks each.
- **The living world (milestone 15)**: nothing in nature is fixed; each layer changes at its own pace, compressed so each is seen at its own scale, as a pure function of the place and the world's day (nothing saved; a column is made again when the day turns, 12 columns a frame (a row in four frames, the whole window in about 200), and the player's blocks always win). Trees (world.c): one per 6x6 cell at a time lives 24-48 game days (sapling, young with a small crown, grown, old with a thinning crown), then stands dead, falls into a 3-long log lying along its fall (its rings at the ends) on a bed of soil, and the next comes up, most often at a new spot in the cell; a grown tree takes its place's form, as real woods do: the cold's is a conifer, a tall trunk under a cone of rings wide and narrow by turns that sheds snow (spruce), dry land's at a desert's rim a short trunk under one flat, wide crown (acacia), a wet wood's two blocks taller with a deeper crown, the plains' as before; and each grown tree is shaped by its world, as a real one is (world.c tree_plan, build/trees over 6,000 trees): by its neighbours, a tree alone grows a wide crown low down on a short trunk and a broadleaf alone forks into limbs under it, each a pole thinner than a block that steps out and up and thins as it goes (from half a block at the trunk to a quarter at its tip, a giant's an eighth more; a trunk whole at its foot and thinning above its fork, as a real stem is no narrower than its branches together), drawn as round poles joined to each other (a block's spare bits hold the branch's width; it stands and blocks as a whole block), and the leaves on them are clumps, not a wall: where a leaf block's picture has a gap between leaves (a fifth of each face) the eye sees through into the crown, to the leaves behind, a limb or the sky, so a crown's edge is ragged and its trunk shows inside, each branch running on into its leaves as a twig half its width (only the drawing: a leaf block still stands, blocks light and is mined whole), while in a wood the shade has pruned the lower half of the trunk bare and the crown is a third narrower on one stem (alone 6.3 blocks wide, its crown 85% of its height; a wood's 4.7 and 45%; real: crowns under 40% of the height in closed stands, 60-90% in the open); a broadleaf's crown is an egg, widest above its middle, a conifer's a cone of whorls widest low down (to the ground alone), a snowy cold's a narrow spire (subalpine fir), dry land's a flat umbrella on two limbs (acacia); by its water, taller where the land is wetter or a shore is near (the rank correlation of height and moisture 0.77; real heights follow the water balance); by the cold, shorter toward the tree line and at it a low mat no more than 3 high (krummholz); by the wind, a tree alone or at an edge on a crest over the land upwind or by the windward sea grows its leaves downwind only and a quarter shorter (a flag tree); by light, a crown leans a block into a gap beside it (every tree with two more neighbours one side than the other); by age, about 1 in 10 big broadleaves away from a closed wood is a giant on a 2x2 trunk (a wet wood's with buttress fins), and some old ones are stag-headed (a dead top over a thinning crown); the cone's lowest ring is above head height in a wood, so creatures walk under it; build/trees checks each of these against its band, no wood cut off at the reach and 134 different outlines; a cell's start is its own, so a wood is of every age (build/climate: the shares of each age as the model's, the wood as thick at the end as at the start). A trunk spot under a block the player put (a roof) grows none; chopped wood stays chopped (build/keeps). Fire (climate.c): a 64-block patch has one chance a world year, late in its summer, by its fuel and dryness as real lands' fire-return intervals (a spot burns every 8 years on a grassland, about 95 in a wet forest, 50 in the cold, never on a desert), most in the dry years, never on a town's land; a burn is a ragged round of 18-31 blocks: the ground lies black 3 days, its trees stand dead 3 and lie fallen 3, then a young wood comes up all at once, and flowers come thick, thinning over the 40 days after as the land fills; on the fire's day smoke rises from its land (a dead creature's grey puffs, leaning downwind; thinner the next day), seen up to 40 blocks off before the land is walked, and from afar (within about 3 patches, 190 blocks) its column stands over the sky, grey lit by the day, leaning downwind and widening as it rises, its top thinning out (thinner the day after; build/whole: from 100 blocks about 4,000 sky pixels on its day, a tenth of that the day after, none 3 days on); in its 5th-6th year the fire's wood mixes back into the wild's a tree at a time (build/climate: 31 puffs in 10 s near a fire on its day, 11 the next, none after; at most a fifth of a burn's trees change on one day). A fire, once burnt, stays burnt: its chance is judged by the climate of its own day, not today's. Creatures (mobs.c): a wild bunny or boar has a year; in spring one mother in two has a young at her side (one in four in summer, none after), smaller, higher-voiced, half the meat, that keeps to her and is grown by autumn; fewer are out as the year turns (3 in spring and summer, 2 in autumn, 1 in winter, 2 more on a town's land), and a grown one grows old (one a minute in 30 in winter, one in 200 the rest of the year): its coat greys, it walks at half pace and rests two times in three, and within minutes (one in 4 a minute, one in 2 in winter; seen old 3-5 minutes) it dies of its age, a low last sound and lying down slowly over 3 s, then the puff, no red (build/pets). The land (world.c, climate.c): a desert's dunes, sand 0-3 blocks over a quarter of its land in ridges across the wind, walk downwind a block every 2 days (their own length in a world year); the sea stands over the lowest shore in a wet year's spring and lays its shallowest floor bare in a dry year's summer and autumn (a sand flat at the water's level); water as made is still: no air at its level beside it (a cave does not open beside the sea), so it never moves until the player wakes it (build/climate); a coast within two blocks of the sea wears back or builds out by up to two, by a field that turns over twice a world decade, so a shore column moves about twice a decade and as often back as out (build/climate). Rivers (world.c): a river winds from inland to the sea, 2-4 blocks to each side (wider toward the coast), its water at the sea's level in a V valley cut down to it, about 1 in 40 of the land, one within about 250 blocks of a start; a desert's river is a dry sand wadi that runs in a wet spring, a cold one is ice where snow lies (build/climate; build/whole sees it from its bank). Ice is slippery underfoot, as Minecraft's (keeps 89% of the pace a tick, pushes as much less): the same top pace, slow to start and to stop, on for about 1.7 blocks when let go at a walk (stone 0.06; build/whole). The ages (climate.c): one long swing of 2560 game days (80 world years) moves the warmth by 14 and the rain by 40, warm and wet first, then cold and dry: at the warm peak the deserts' rims green (19% of land to 10%, as the green Sahara), the cold draws back and trees climb; at the cold peak deserts widen (24%), the cold spreads, ice caps of 1-3 blocks spread from a tenth of the land to a fifth (the last ice age: a quarter), the tree line comes down, and frost breaks steep high faces into gravel scree; what the land was made with (a wonder's place, the start) keeps the made climate (build/climate). Where the land made again rises into the player, they stand on top of it (build/keeps). Measured: the trail logs wood taken from a wild tree with its age and form, and its shape (alone, edge, wood or tree line; giant, flag, leaning, stag-headed, spire: TK_TREE), each walk into a fire's land, black or in flower, each fire's smoke come in reach, each young one born, wild one grown old and wild one dead of its age near the player, and each walk onto a flooded shore, a bare sea floor, a dune, a coast that moved, an ice cap, scree or a river's valley, and each return after world years away (TK_LIFE). Time away (world.c): for each 4 real weeks between visits nature runs on a whole world year (20 at most a return; whole years, so the season stays where play left it), so the woods, dunes, coasts and the ages have moved when the player comes back; and the wild comes over what they made: bare soil they left (dirt, farmland with nothing on it) grasses over in its first year (80%), their cobble takes moss as damp as the land is (a quarter a year on plains, 40% in a forest, 15% in the cold, never in a desert). No word says so: the green walls are the sign (build/climate). The land's look (climate.c, render_tex.c): blocks wear their conditions, as real ones do: grass and leaves take a place's climate (dry land's grass cures gold, more in a dry year; the cold's is dark and blue-green; a wet land's deep green; picked a column at a time with a grain, so a zone's edge is a belt), a fire's black ground is ash, a dead tree's wood (standing snag or fallen log) is bleached grey, a burnt one's charred black; stone and cobble are mossed on wet land, sun-warmed tan on dry, blue-grey with pale lichen in the cold; winter's snow lies by the climate (none on a dry land's grass and leaves, more in the cold); water takes the climate too, as real water's colour is what is in it and under it: clear turquoise on dry land (the sand shows deeper through it), a darker deep blue in the cold, green-brown and murkier on wet land, one colour over a reach of water (no grain: the change is one front); the soil keeps the past days' rain, as real grass greens within days of rain and cures in a dry spell: the share of the last 3 days' hours it rained against the place's usual share moves its grass and leaves a look greener or drier (worked out on a 32-block grid at the day's start, blended between; the land's looks as a whole unchanged; build/climate: 3 days of rain 15 points over a place's usual leave it wetter 75%+ of the time, 3 dry days where it often rains drier 70%+, 3-15% of columns turn in a day; the trail logs walking onto land green from rain or cured by a dry spell, TK_LIFE); the soil's water is a crop's too (world.c): in a drought (15 points under the usual) a crop grows at half pace and in a deep one (25 under) a young crop wilts back a stage, unless water lies within 4 blocks (irrigation, as real fields are watered); in soaked ground (25 over) it grows at half pace and a ripe crop rots back (about 1 in 10 a minute), as real crops drown in waterlogged soil; rain falling on it grows it half again as fast (build/wonders, on dry ground away from water: a deep drought 3x as long to ripen, irrigated as usual, soaked 2.5-4x; the trail logs each crop wilted or rotted, TK_CROP); rain soaks the open land (what is under the sky, not a cave or under a roof) in seconds, drawn about 28% darker as wet soil and stone are, and it dries over a minute; snow does not wet it. No block id is spent: a look is a recoloured copy of the block's palette, picked per column when it is drawn (build/whole: each look's colour against the made one; the window's looks are the climate's).
- **Corners (render.c shade)**: within 4 blocks of the eye a block's face is darker toward a corner where blocks meet (ambient occlusion: a shut corner takes up to 47% of the light, fading out toward 4 blocks), so the faces read as shapes up close; not in the dark (build/craft keeps midnight grass seen). Cost +2.5% a frame (make cpu-lk).
- **Grown textures (grow.c, render.c color)**: the natural blocks (grass, dirt, stone, sand, gravel, bedrock, leaves, logs) are not drawn pictures: at start each grows a 16x16 tile (a texel is 6.25 cm, Minecraft's density, the most the 160x120 view shows) by the process that makes the real material. Grass: tussocks on a jittered grid, each its own vigour, bare soil between them, cured tips in autumn, flowers in spring, snow in the hollows in winter; its side a turf fringe over topsoil and subsoil. Dirt: humus mottle and pebbles lit on top. Stone: beds 3-6 texels thick, each its own tone, bedding planes weathered back in runs, joints a bed or two apart that end or jog, a shadow under each crack and a lit lip over it. Sand: ripples grown by hopping grains (Nishimori and Ouchi), crests across the wind, dark grains in the troughs. Gravel: packed stones (a Poisson disc) of four rocks. Bedrock: crushed blocks with wide seams. Leaves: each leaf its own shade and, in autumn, its own colour. Bark: fissures grown up the trunk (they drift, rarely close, a new one opens where a plate is wide). A log's end: year rings, wide in wet years and narrow in droughts, heartwood, sapwood, bark and a drying crack. The tiles wrap and are laid by the world, not by the block: each half-block patch reads from its own place in the tile (beds run on across a cliff, ripples across a beach), so no 1x1 grid shows; an edge shows only where the shape turns (light, corners). A land's look goes by where a texel is, not a share of the palette: wet rock has moss in its cracks, cold rock pale lichen on its lips, wet bark moss in its fissures, a dry land's grass cured at the tips. A face's light is folded into its shade at draw time (sides lean blue). Cost: no RAM (a block's 256 bytes, the lying logs' two tiles hold the log's ends and grass's sides), +0.6% CPU a frame (make cpu-lk). build/tiles checks each tile shows what grew it, and fails with the cause switched off; `build/tiles FILE.ppm [SEASON]` draws them all. Made things (planks, cobble, bricks) and ores keep their 8x8 block, as real boards and bricks show theirs.
- **Light's colour (render.c moon_add, fire_add, sun_add)**: shade below full light is not grey: where the sky gives the light (night, shadow) a little blue is added (moonlight), where a torch, placed or in the hand, is the brighter light a little orange (firelight), so a torch at night lights warm ground, not a brighter blue one. A low sun (under 30 degrees, sky.c sun_refresh's sun_warm) is a second, warmer light: where a face squares toward it (n·sun over 1/4, no torch, not the cloud's or the march's shade) the gold of sun_add takes the firelight's seat — a golden morning side and a cool blue side, gone at noon, when the day's light is white again; no mark in the view's key, so the per-pixel grid dithers the seam between them (the dot was already there for the shadow's march, so the gold costs a compare a sample). Where no light reaches (level 0: no torch, no sky) nothing is added, so a closed room or a cave at night is dark, not navy; a grown block's side leans blue most at half light, little in the dark. The add is by the pixel's brightness, for every step of it (a corner's shade or a grown face's light falls between the light levels' steps). build/craft: midnight stone leans 8 or more bluer by the moon than in a torch's dim edge, where it is warmer than blue. A closed stone room at midnight: its walls 6 or less bluer than red (the old render: red 11, blue 67).
- **The sun's cast shadow (render.c shade, sky.c sun_refresh)**: while the sun is up (a cloud's own shade takes this face first, with the torch in it filling back in) and a face stands before a cell the sky lights to its full level, a march steps from the face's source toward the sun: four steps of 0.8 of a block, then each of the next two 2.4 times further, last past 24 blocks. The sun is half a degree wide — near a point light — so a hair's gap of ray beside a block takes its light whole, and a march whose steps grow cannot miss such a gap: the near steps find a trunk's shade, the far steps a ridge's (the reading behind soft signed-distance shadows, applied to a point light in a voxel march, where no signed distance is needed for that). A shadowed face keeps 6 in 10 of its light (SUN_K, 150 of 256); the shadow is its own mark (key bit 27), so the view's per-pixel grid never blends it into a lit cell — at the edge the nearer lit cell shows instead, as the dither of the corner shade does between steps. Night casts none (the moon's hour stays the Gloom's: the dark that breeds is not carved up). Not on a planted cross's picture, not where a torch lights the cell, not under the sky's light level. Measured on the Pico model under QEMU (600 scripted frames, toolchain 15.2.rel1): +3.3% of a frame on the average, +9.2% on the worst, against no march; headless-lk: 3,000 frames, the dirty rects the same as a full render, RAM unchanged.
- **Open in the land**: gems have no sink (the beacon is an ordinary glowing block); food, HOE, DOOR, bricks and paints feed no goal; pets do not touch the night (the moon does: Moonlight above). PLAN.md 16.2 lists them with fills; none is built.
- **Frame governor (render.c, board builds)**: on the board the picture coarsens on heavy frames (lighting detail first, then resolution) to hold 30 fps at 250 MHz; at rest it is full (PICO.md).
- **First real board run (2026-11-11, a Pico 2, USB only)**: the benchmark ran: 599 frames, avg 28.9 ms, worst 41.2 ms, 45 over 33.3 ms (7.5%, none over 66.6 ms), 2.29 cycles per QEMU instruction. It fails the 1% band at full detail. Not measured on a board: the screen, audio, input, WiFi, and real play with the frame governor on (HISTORY.md, "The first real board run").
## Blocks follow their place
A block is its material plus the state of its spot, not one fixed picture. A column's look (grass and leaves: dry, cold, lush) comes from its climate and, in a neutral land, from the spot: lush within 4 blocks of water, cold more than 22 blocks above the sea. Living wood is dark and mossy in wet or cold land; soil is pale dry or dark damp; sand is bright dry, grey cold, dark wet; autumn leaves blaze in a wet land, dull in a dry one, and a cold land's conifers stay green. The sound follows the same state, by the process that makes it (SOUNDS.md, The ground and the water): each ground has its own step, dig and break (grass, soil, sand, gravel, snow, stone, wood, leaves, ice); rain or a wet land adds a film of small bubbles, a soaked one squelches as mud, a dry land and autumn's leaves crackle, frost hardens and brightens, ten degrees under freezing snow squeaks, wood rings longer dry and shorter wet, a snag's dead wood hardly rings, lying snow is stepped on as snow. Water sounds by its depth and the speed: a splash duller and with bigger bubbles the deeper, louder the faster; a swim stroke every 0.75 s, dull with the ear under; running water near (a river by its depth and flood, water spreading or falling) is a held bed like rain, and the shore's wave laps only by still water. Checks: build/sound (each state in its loudness band; 14 causes each move their sound their way, and all fail with the state ignored). Water's tint counts water columns only. Checks: build/whole (look and autumn bands).

- **Real play only, learned by playing**: whether a new player finds the use mark, recipes, trails, eggs and the
  old pit without the cut text; the time to each first (the trail has it); what a player does with no goals shown.
- **Real play only**: balance and pacing.
- An artist's hand on the art; a trademark check on the name; button remapping; text size on the real screen.
- Two players on one Wi-Fi (PLAY TOGETHER; same network, or far apart as below): the host plays their world, pauses, PLAY TOGETHER, OPEN TO FRIENDS. The friend picks JOIN A FRIEND on the title, then the world; the host says yes (LET SAM IN) to each person. Each player types a name once (up to 8 letters) and picks a hood color (6); the name shows over their head, in JOIN SAM and SAM ASKS TO JOIN. Each copy of the game also has its own hidden number, so two friends with one name stay two people: the second shows as NEW: SAM. The world is the host's: the friend gets its seed and changes and the host saves what the friend builds. The items and health of each friend (the last 8, told apart by that number) are kept on the host's side, per world, so nothing moves between worlds; the friend's own saves are not touched. A lost block message is sent again. When the host quits, the friend is back at the title. Items are given only if the other takes them (use on them), hits only when both set FIGHT: YES. The ping is in the menu. You see the other one walk, hit, dig, place, hold an item, eat, get hurt, sit in the raft and fish (rod, line, bob); your own hand pushes forward to place and comes to the face to eat. Both games must be the same version. Not shared yet: animals, monsters, chests. Far apart (only in a build given a server's address, `LK_RELAY=a.b.c.d:port`): the host's screen shows a 4-letter code, the friend picks TYPE A CODE, and both talk through `tools/relay.c` (`make build/relay`), which only passes packets between the two. The server is not hosted anywhere yet and has no guard against guessing codes or flooding. Tried: the Pico 2 W joining a Mac by code through a server on the same Mac. Not tried: a real link over the internet.
  their block changes. The clock follows the first copy, and the pause menu has a Players list with the ping (there and back, ms). Use on the other with an item offers one, and their use on you takes it; hits count only when both set FIGHT: YES. Not shared: mobs, chests; a lost packet is not sent again. The Pico 2 W is not tried.
- The card game (games/cards/) follows the current game; rebuild it when the game changes.

Edges against the sky are smoothed (render.c smooth_rows): a slanted edge of a hill, trunk or tree top steps by 1 screen pixel, not 2. Nothing else is smoothed.
