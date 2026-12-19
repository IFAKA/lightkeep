# LIGHTKEEP: the game as it is now

The current state, in one page. Why each piece is the way it is, with the research, models and bands.
When the game changes, change this file in the same commit.

**Where it is going (agreed 2026-12-19, not built):** a survival sandbox for a console that
plays only this game, picked up in free moments. One in-game day is one sitting: power on into your world, a day
of gathering and building, a night of real danger from creatures that hunt you, a dawn card at sleep to stop on.
The photos, album, towns, regions, wonders and goal tabs are to be cut (about 28% of the code); this page still
describes them because they are still in the game.

## What it is
A block-world game for a Raspberry Pi Pico 2 console (320x240, 30 fps, 400 KB RAM, 8 buttons + 2 sticks),
simulated on the Mac (`make sdl-lk`, `make web-lk`). Own code, art and names. The name: HISTORY.md, The name.

**The player it is tuned for** (milestone 10, the player): a try-hard who has played block games since 2012 and
Clash Royale for ten years. Fun is real decisions, where skill beats luck and beats stats, and progress means
building abstractions (a layer that does a solved chore for good) rather than bigger numbers. No endgame.

**There is no creative mode for players.** The game is one game, one loop: the world's hungry animals answer what you grow and
store (PLAN.md 17.3), and a mode with no stakes (flight, no harm, free blocks, hunters that let you be) is not part of that loop.
A build with `LK_DEV` has one for testing, the same world with only the player's powers differ: flight, no harm, hunger or air,
every block and recipe free and never used up, a block breaks at once and drops nothing, and the night's hunters come as ever but let you be (build/moon). `LK_DEV_MENU` adds its row to the new-world screen
(`make sdl-lk DEV=1`); every check builds with `LK_DEV` and still runs creative worlds. A creative save loaded in a build without
it is played as survival.

**The yardstick** (HISTORY.md, "What the best game means"): a player's lifetime return, judged like a
portfolio. Each driver of fun decays with exposure. The allocator (alloc.c) picks the one each visit leads
with, and the diary, tally and trail measure what play actually does.

## The rules every piece must pass (KEEPER, milestone 10)
1. No dominant answer: a choice whose best option wins over 60% of model situations is redesigned.
2. Skill compounds: a planning policy reaches goals about 80% of the time, a gut policy about 50%.
3. Every setback is preventable with what is shown; threats are announced with numbers.
4. The game keeps the books: every number a decision needs is on screen when it is made.
5. Generated content only generates choices.
6. No streaks, timers or penalties for being away; nothing decays or needs upkeep.
Each piece's numbers come from a model in `hal/` (bands checked by `build/balance` and the drivers), then real play.

## Learned by playing (2026-10-21)
The game is learned from the world, not from text (HISTORY.md, Learned by playing):
- **Shown before told**: what can be used shows the **use mark** (four corners round the cross on a table,
  furnace, chest, door, bed, old light, lit light or beacon); a wonder's sleeping light glints when you are there;
  a town's dark ways are the ones with trees along them, and a way the hunters came in by wears to GRAVEL (their
  tracks); the night's first growl comes from the darkest way; the world's first town comes with an old pit (a
  trap) at its nearest mouth, so its first hunter falls in where it is seen.
- **Told only after a try** (`/* answer */`: a pick too weak says so once the block has crumbled; the unlit trap at
  dawn) or **for a rule with no body** (`/* told: */`: a region's rule card, the parents' time limit).
- **Hints only when stuck**: a goal's how-to line shows after 10 minutes of play with no goal reached; the marker to a
  wonder's light only after 3 minutes there unlit. Recipes show by possession: once their result or an ingredient
  is in the bag or the collection.
- **Nothing lives only in a menu**: the player does not pause to look for features. D-pad down in play is the one
  guide: its marker goes to the plan, a star, a present, the next light, an open region (or, short of lanterns inside
  one, a town to set), home, the start.
- **The guide is one marker in the world** (guide.c, marker.c, kit_pin; PLAN 18): the same for every kind (a grave, a
  bed, a mark, the start, the way back's next point, a photo, a light, the plan, a star, a present, a region). Where the
  place is on the screen, by the renderer's own camera (yaw, pitch, lens), its icon (16 px, one size at any distance:
  a block is 46 px wide at 5 blocks, 4 at 60 and under 1 at 300) stands on a dark plate with a gold ring (so it reads
  over snow, sand, grass, water and cave dark alike) with the blocks to go on a label under it. Out of view (aside, behind,
  above, below) it is pinned to the edge of the free box (x 16-304, y 52-162 for its centre: clear of the toasts, the
  hearts, the hotbar) on the line from the view's centre toward the place, with a chevron on each edge it sits on, so
  the edge says left, right, up or down. Low on the screen its label goes over the icon, off the HUD. It clears on arrival
  (3 blocks, and under 4 up or down); a way back's target is the next point; no band at the top is reserved for it.
  A spot the player marked is also a candidate; a pet just named opens its wardrobe.
  A town's beacon opens that town's job (the TOWNS tab), or a THIS TOWN'S JOB row in the travel list.
- `lint-ui.sh` refuses an instructing toast (PRESS, USE, DIG, FIND, LOOK...) not marked as an answer or told.

## The layers, from seconds to forever
| Scale | Piece | Files |
|---|---|---|
| seconds | Mine, place, craft (wood, stone, iron tools, torches that light 13 blocks, fading a level every 2 (Minecraft's torch halved), coal in clumps of about 6, furnace, farming); the cells' hungry hunters by night; water; caves | world.c, items.c, mobs.c, render.c, lightkeep.c |
| hours | **Keeps**: founded BEACONs; site numbers, four kinds (WATCH, GRANARY, MINE, ROAD), a cost tier that rises with each keep. **A town eats its wheat**: each dawn its people eat 3 wheat from its store (the median winter's break-even, build/balance --keeps -v); with less it is HUNGRY that day, the store reads 0, its wood, stone and ore stop and its works stand still (the PLAN row says HUNGRY; A on its beacon answers NO WHEAT), until wheat is in the store again; a region's towns eat from their region's store. **The hearth** (the sign in the world): a fed town sends up a thin, pale smoke column a few blocks from its beacon in the cooking hours (the morning after sunrise, the evening before sunset), seen from up to 128 blocks like a wildfire's but thinner, paler and lower (at most 8 hearths painted); a hungry town's hearth is cold, no column | keeps.c, render.c |
| nights | **The hunters come to a town** (LIFE.md 14): no raid of its own, the town's eco cell's hunters: its pack (life_pack of the cell's count), its boldness (the land's gene, what it has learned of your food, less what it learned of harm), its hunger (few grazers, a dark moon). With food at the town (its wheat, the cell's) the ones bold enough come at dusk, as many of them as the food draws (pack x F/(F+8), F the food units there: a small field sometimes sends one, a rich one most; life_raid_share) while you are within 32 blocks, up to 12, 4 out at once. A town has 8 ways in (N, NE, ... NW), each a mouth 10 blocks out; a way is as dark as the trees and leaves along it (a lit mouth less), and a hunter picks by darkness (half the darkest, a quarter the next), tries that mouth, goes round to the darkest it has not tried (3 at most) and comes once more later. A mouth's answers are physical tests, all counted: a WALL (2 high) holds what is under 40 kg (a bigger one breaks its top block, open for the rest) unless its top is all GATE (IRON); WATER holds what does not swim (a hunter born on wet land swims); LIGHT holds what is not bold enough (112; a GUARD town's lights 160); a DOG warding it holds all but the boldest (160). Through, a hunter bites its night's food from the store, wheat first (by its mass, Kleiber's kg^0.75: a 5 kg fox 2, a 40 kg wolf 10, a 300 kg bear 43; up to double when starved), and goes; the ways it came by wear to GRAVEL. The book splits bites into luck and choices against the cell's best single answer; a held night (2 bites or fewer, build/dark: a reader of the ways and the cell 74% of nights, a gut player 16%, none 0%) pays 3 days' yield. A region's land takes one answer (ASH water, BARE your blocks, DARK light; FLOOD floods the low mouth at dusk). A **trap** (the mouth's middle dug 2 deep; a torch in it is bait, not a light across the way) holds the first hunter there; lit at dawn it stays: a **CAT** (under 8 kg) MOUSES at its town's store (one more mouser in the cell: the mice eat less) or RESTS, a **DOG** (8-60 kg) WARDS a way, CARRIES a region's road or RESTS; 4 a town. **Every town has its night, you there or not**: at dusk each town you are not at plays it off screen, the same draw and mouth tests on its ways as last read (a town never read: its ways open), and what gets through takes the same from its store, wheat first (**a town lives on its store through winter**: on a day its soil is frozen its fields give no crop, so a raid then takes what cannot regrow; cold lands have long winters, warm lands none); a dog's town that holds pays a day. You see it as the store's number and the gravel tracks at its ways at dawn. **The night comes to your food, town or not**: with no town within 32 blocks at dusk, the open food around you (ripe crop 4 units, young 1-2, a chest with its lid up 8; 4 units at least) is a camp, centred on its food, its mouths 8 blocks out; the same pack, ways and mouth tests, but a raider walks to the nearest ripe crop or open chest and eats it (the crop falls back to young, the chest is knocked over); a sealed chest is safe; no dog, trap, book or pay at a camp; the signs are the growl, the gravel tracks at dawn and the eaten field (build/loop: every land meets hunters at its food by night 1) | siege.c, tame.c |
| forever | **Marches** (milestone 12): past the home ring, land dealt from a deck of 8 rules (ASH, FEN, DEEP, BARE, RICH, WILD, DARK, FLOOD), claimed with lanterns, made SAFE by 3 held nights (a safe region opens the next circle); **works** (a keep makes TORCHES or LANTERNS); **roads** carry stores home; **charters** master a march and halve that rule's penalty everywhere; **records** per kind of land; after 8 live marches the oldest settles into a daily gift; **edges in the world**: the region you stand in is edged by a seam of light in the ground: on its four sides, a top face within 0.9 blocks of the side takes a bright core and a soft glow (soil, stone, snow, a floor or a lake; a cliff, a tree or a hill in front hides it), coloured by what the region is to you (grey out of reach, pink open to take, green yours, violet home), fading with distance and into the same fog as the ground, breathing over about 2 s (8 steps); seen where the ground is drawn (about 24 blocks; the side is followed to 48), nothing in the sky (render.c, one crossing per ray column, 6 B of column state, no new rays); crossing a side rings a bell (up going out, down coming in); the region's sign shows 3 s on each step in (the next step brings it back); its night is its land's: the sign and the TAKE screen show the land's hunters (their pack, the bigger kind's kg; siege.c dark_land_hunters), not a count added by distance or by a missing GUARD | marches.c |
| days away | **Wonders**: 7 kinds with old lights; lit, each gives a gift and wakes its land (lands.c: grass blooms, crops ripen in half the time); travel by light between lit lights and beacons | wonders.c, lands.c, travel.c |
| always | The night sky of the real date (moon phase, stars, a falling star to find); one soundtrack in one key | sky.c, audio.c |

Around them: pets (a bond that grows, mobs.c; milestone 13 cut their requests and finds), the collection
and hats (album.c; its last 15 entries are the **lives** of LIFE.md: frog, bat, moth, dragonfly, heron, mouse, otter, water strider, crayfish, worm, cave
cricket, blind white fish, spider, fish, tadpole. A life is found by SEEING it: close (its reach, 3 to 18 blocks), in front of you (within 60 degrees of where you
look) and not behind a block that stops light, checked where the life is ticked, never in the draw; a hint says where to look, never a button; an
unfound one shows as a shadow of its picture; their bits are the profile's last word, so an older profile loads with every old find), the camera and photo wall (photo.c; a photo is its record and its **shell**, and it exists only with both (shell.c, render_rec.c: a second copy of the drawing records only the cells, columns and edits the picture reads, over about 40 (a plain view) to 160 (water) frames on the board's model, in slices of cells held to the update's room by its own count (`svc_update_so_far`: 1.25 M instructions with the camera held still, 0.8 M while it moves, a quarter of that on the flash's frames when the held view is drawn whole), so no frame is over 33.3 ms; packed a few thousand probes a frame; the small and title pictures are cut from its bands; the white flash, then the camera's DEVELOPING THE PHOTO n% bar with a little film beside it and the controls line under it, cover the wait; the bar and the film are one number: the film shows the share of its rows the recorder has drawn and the bar is that share of 0 to 95, so the film is whole exactly as the draw ends; then SAVING THE PHOTO n% (pack 95, write 96 to 99) and at the store the bar is 100, the film's frame flashes for 4 frames and the words are PHOTO SAVED!). A photo opens in one function with one path: the shell is read from its place in flash and put into a window that holds only it, exact in one frame, with no world made, no bar and no stand-in picture (the sun shadows are in it: the recording copy draws without the sun map, so it reads every cell a shadow march touches). There is no other way to open a photo (no medium picture, no world rebuilt, no SHARPENING or OPENING bar, no older photos: an album of an older build is not read). It cannot fail by construction: (1) the shell is bounded: each part has a byte budget and a count cap that sum to under 3,836 B (a static assert; a view that reads more has the farthest items left out and counted, `photo_shell_cut`, 0 in every test scene; the longest measured 2.7 KB), so a place is one 3,840 B flash sector (a number of 4 B and the shell) in a blob of its own, MAX_PHOTOS 64 places (240 KB of the blob's 276 KB); (2) the place is chosen at the click (a free one, else the oldest's) and the record is written last (shell, its number, then the record and the header), so there is never a photo without its shell; (3) the shutter is a state: it is ready only when no photo is being stored and no world is arriving under the view (the camera's bar reads WAIT: THE WORLD IS COMING IN), a click when it is not makes no photo and sounds no; (4) nothing cancels a recording: leaving the camera (START) waits for the photo to be stored (twice the recording room as nothing else is drawn, about 3 s for a plain view) and a flash write the flash refuses is tried again the next frame; (5) the edit table's overlay for an open photo has reserved room (EDIT_SPARE 128 edits and EDIT_OVCH 16 chunk slots that the world never uses), so laying a shell's edits over the table cannot fail. build/rush proves it over 60 scenes (both modes, every slot, a window whole and arriving, the first click 0-90 frames after the start): photos taken == shells stored == photos opened by a shell). The album is the 64 newest photos; the grid never waits (its small pictures, a ring of 64, are cut from the recording; no photo is kept in RAM)), places and the way home (guide.c), the player's own
plan, said back at goodbye and welcome (plan.c), the title's moving picture (title.c), name ideas (words.c),
saves (save.c).
Every quit to the title (the pause QUIT, the goodbye card, REST) ends on a wallpaper (SC_SEEYA): the title's picture and logo, no menu; any button goes on to the title.
A refused save (slot full, flash fault) is never silent: every save goes through save_now (lightkeep.c); a refusal toasts COULD NOT SAVE (once for autosaves) and is counted (TK_SAVE). SAVE AND QUIT then stays in the world, the pause screen says COULD NOT SAVE: FREE SPACE and the row reads QUIT WITHOUT SAVING; pressing it again leaves without saving.

KEEPER also means: no hunger damage, the night's danger as a HUD number (HUNTERS on you / their pack, shown only while one is; nothing is sent at you: the night's danger is the cells' own hungry hunters, LIFE.md 13), and a death drops the bag where the
player fell, marked in PLACES.

Food: hunger takes 2 points a minute in play and only stops healing (under 16). Wild food (apples from leaves,
a boar's meat) comes at odds x 2^((30 - stock) / 6), 4x to 1/16x, the stock being the stomach and the food
carried: it settles near a day's hunger (30; 10 .. 45 from half to 4x the effort, build/food). Farms keep
their yield.
An apple is seen before it is picked: a leaf holds one when a hash of its place falls under the same odds the leaf's
drop had (items.c leaf_apple, taken once each game hour, nothing stored), drawn as a red round with a shine on the
leaf, and breaking that leaf gives it (a plain leaf never does). Hungry with nothing to eat (stomach 13 or under, under
an apple's worth carried, not creative or daily), food in view gets a sign: a small apricot star of its own light in
the open beside an apple, on an eatable mushroom, over a boar near and ahead, only where the eye sees it (no block
between), a look every 0.8 s at stomach 13 down to 0.2 s near empty; gone once you carry food or eat over 13. Never
told; raw meat eaten the first time answers that a furnace makes more of it. food_sign_at is the hook for fish
(build/hunger).

Fish (fish.c, ALIVE.md 10): a FISHING ROD (3 sticks and a sapling at a table) casts a bob where you aim, up to 16
blocks. No fixed kinds: a fish is a size, bigger in deeper water (one block: 0.13 kg on average, six: 2.9 kg). How
many bite follows the water: depth, cover (a tree's crown over it 1.9x), the water's own warmth (it swings 0.7 of the
air's; best near the place's year mean + 6 C, a twentieth in midwinter, none under ice), dawn and dusk a sixth more;
a spot fished out halves till the next day. Shown first: rings rise where fish are, four times as many at dusk, a
big one jumps; hungry, a rise glints like other food. The bob dips (a nibble, a plip), then goes under (a plunk): strike in half a second to a second. On the
line the fish runs and rests by its mass; a tension bar under the cross and the line's colour (white, yellow, red)
show the pull: reel while it rests, let a run take line, turn your view away from its run to tire it. Reeling against
a run snaps the line; 40 blocks out it breaks. Landed: RAW FISH by the wild food rule (it stays in build/food's band
at 0.5-4x the need), cooked at a furnace. Saved: the best fish's grams and the count (4 B). TK_FISH logs each cast,
strike, loss and catch with its size. build/fish (25 checks).
Fish seen in the water (LIFE.md 4): in clear water 1-2 blocks deep, by day and out of the rain, fish show as dark
shapes cruising under the face: a single one by its size (forked tail when near, a dash far off), small ones under
0.1 kg as a school of 3-5. Each 2x2-block square shows one in a 30 s slot by the spot's bite rate, so where they show
is where they bite (a cast there takes 1.36x a blind cast). None in deeper, murky (a lush bed) or dark water. Walk
within 2 blocks and they dart off with a swirl and stay away 40 s (the spot bites a quarter as often meanwhile);
sneak and they stay. TK_FISH 7 logs each scatter.
Tiny life found by its rim (the readability pass, LIFE.md's risk "too much on screen"): a worm, a frog, a mouse, a dragonfly and a bird on the
ground or a trunk are drawn with a rim one screen pixel (a ray, 2x2) wide round the body, outside it, in the body's own
colour at an eighth (a shade-matched outline, not black), and every row of the shape at least a pixel; the frog's gold
eye shows sitting and leaping, a worm has a wet shine. At 3 blocks each covers 24-47 ray pixels, 3.5-6 across, and a
third to two thirds of them stand at 3:1 against what they cover, by day, at dawn in rain and on a soaked night
(build/fauna, found).
Worms after rain (LIFE.md 5): in rain, and on soaked ground after it, pink worms lie on open grass and dirt, most at
night and at dawn (all out in rain, half out with the tail in the burrow when only soaked), more where the land is
wet and green, none on dry ground, under snow, in the cold, or near a placed light (4 or more). Nothing is stored:
each 2x2-block square rolls in a slot of a 16th of a day. A break press on the block picks one up (WORM); a spade of
rich wet soil turns one up 44% of the time, poor dry soil 8%. A worm in the bag goes on the hook at the next cast
("A WORM ON THE HOOK", an answer) and doubles the bite rate until a bite takes it; a cast reeled in unbitten keeps it.
By day in rain thrushes and crows come down to the worm ground (outside the place's bird count). TK_WORM logs each
worm walked by, picked, dug, hooked and each bird that came.
Frogs and tadpoles (LIFE.md 6): frogs sit on banks (grass, dirt, sand or gravel beside water a block or two down),
as many as the place holds (frog_k: the land, wet most and dry least, the season, none under 5 C or in winter), at
most 2 near, half as many by a river; nothing is stored: each bank rolls in a 45 s slot. A walker within 3 blocks
makes one plop in (a ring and a plip); its eyes show at the water's top for a while. A sneak gets within 1.2, and a
break press there takes it (FROG). A frog in the bag goes on the hook in water 3 deep or more, or when there is no
worm ("A FROG ON THE HOOK", an answer); only a fish of 0.25 kg up takes it (life.h's window for a 25 g frog).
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
3 nearest within 16 blocks) and the light in your hand, up to 4 each. Moths at a light within 3 blocks of water fall
in: bites, rises and fish seen there up to 1.5 times. TK_BAT logs bats out (from which roost, to what), moths at a
light, bats hunting at one, and bites where moths fall in.
Heron, dragonflies, striders, crayfish (LIFE.md 8): a heron (SK_HERON) wades still in water 1-2 deep, mostly at dawn
and dusk (4 times as likely as at night, 2.7 as by day) and in proportion to the take (fish_rate, so 2-deep open water
more than 1-deep: its chance in a cell is the rate over 200, none under 40); it is drawn tall and grey, a long pale S neck, a
yellow dagger bill, a black crest, thin legs and a ripple ring where they enter the water, its feet in a water block; flying,
broad slow wings with dark tips, the neck folded, the legs trailing. Every few seconds it may
strike, taking a frog on the bank within 4 blocks or a fish the life.h window holds (a miss now and then). It flies off
slowly, away from you, at 14 blocks when you walk and 8 when you creep. Dragonflies (SK_DART, 2 at most; from above, a long thin body and two pairs of clear wings that flicker) hover and dart
over water only on a dry, mostly clear day of 15 C up (all from 20 C), none in rain or at night, and swerve off at 3.5
blocks. Wind is not modelled: calm means no rain and little cloud. Water striders (no slot, hashed) stand dimpling
still water in the warm season, never on a river. A crayfish (hashed) sits in clear shallows over stone, gravel or
sand; the break press catches it by hand into I_CRAYFISH, food and a bait that bites 2.4 times as fast as nothing;
herons and fish eat it. TK_HERON logs herons seen, flushes (walking, creeping), strikes, crayfish seen, caught, on the
hook, striders and dragonflies seen, and the otter (codes 10-15).

Otter (SK_OTTER, 8 kg): on water with fish take of 140 and over (a heron's 40 times (8/1.5)^0.75), most at dusk, then night, shy and never a
danger. It swims with head and back out and a wake, dives (rings, bubbles), comes up 3-6 blocks on, and hauls out onto the bank to eat a
fish; it dives away at 12 blocks of a walker and 6 of a creeper. Bites within 4 blocks of a fishing otter drop to a quarter for 40 s. A fish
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
(5 hunters the usual, 12 at most), its hunger (a spring wake, thin grazers, the hungry days after full moon) holds your 70 kg, and its boldness
(eco_bold) plus its hunger is high enough. A lone 50 kg fox never; a pack of five may. It comes by night: in the dark hours before the moon is
up (the full moon's evenings none, three days after full moon 2.5 hours) every hour, else one hour in seven. It shows first: it watches from 22
blocks, follows at 9 with a growl, and only then closes in (3 seconds at least before a bite). A light of 4 or more at your cell drives it off
for the hour. Days 2-4 after full moon are about 2 to 4 times as dangerous as the nights round it.
TK_HARM logs watched, followed, bit, driven off and held back.

Mob slots by need (LIFE.md 4.1, mobs.c mob_slot): the 8 slots go, lowest to go first, to a grazer sent to cover, a grazer out of your sight,
a grazer in it, a pet, a hunter; a march's raiders are never taken. A new hunter (a fox, a
den's) with no slot free takes the lowest need's; a pet takes a grazer's; a guard takes a free slot or a grazer's. A mob out of sight is
taken at once (as if it had walked off); a grazer in sight is sent to cover instead: it trots away from you and its slot is given once it is
out of sight, so nothing vanishes in view. TK_SLOT logs each (taken, or sent to cover, with the need asked and the need given up).

Body heat (body.c, milestone 16): what you feel sets a heat your body drifts to, half the way in 30 game minutes, as
Cataclysm: DDA's: the air (the climate with its season, 5 C either side by the hour, under ground the year's mean as a
cave's), less the wind where it reaches you (3 C, a storm's up to 8), less wet clothes (soaked: 15 C), plus a placed
light's fire (20 C beside it, none 8 blocks off), the clear sun (3 C), a roof (5 C) and walking (2 C). Felt under 0 C
you shiver (the hand shakes) and stop healing; under -10 C the cold takes a heart each 16 game minutes (gentle: 32;
peaceful: never). Rain and water wet you (heavy rain soaks you in 8 minutes; to the waist at once); clothes dry in 2
hours in still air, 20 minutes by a fire. So: dry at 10 C, fine all night; soaked in the wind at 0 C, a heart lost
within about an hour; a fire or a roof saves you. The start's land only chills on winter nights; cold land's winter
nights need a fire or a roof (build/body). Signs: your breath shows in air under 5 C, drips fall across the view
when wet. Snow on open ground walks a fifth slower. Not saved: a loaded world starts you warm and dry. The trail
logs each change of the body's state (TK_BODY) and a heart lost to the cold (TK_HURT "cold").
The wild and the weather (mobs.c, milestone 16): in heavy rain a wild bunny or boar goes under cover (a tree's
leaves or a roof within 6 blocks) and stays there until the rain eases, as deer and hares take to trees; one fewer
comes out (build/wild). Trail TK_WILD.

Moonlight (sky.c, mobs.c, milestone 16): the real date's moon lights the night. In the week round full moon a clear
night is a step lighter (daylight 2, a lighter blue sky, only the brightest stars), and the grazers come out to graze; in the week round new moon the
night is darker, and the hungry hunters' dark hours follow it (above). Cloud hides the moon; a world with no date has no moonlight (build/moon; trail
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
flies up as you come within 10 blocks (5 on a town's land: birds get used to people), with a wing sound, and most fly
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
run, half on a town's land; with a food it likes in your hand it lets you come. One running starts the others within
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
grazers off (grazed: 3 in the scrub for 1 in the open), so a wood spreads from its thickets. A town's land has none.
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

Soil food and frozen ground (world.c, milestone 16): a farmland hoed from grass is rich, from bare dirt already poor.
A harvest tires it a step one time in three (rich, tired, poor, spent: a field cropped without rest is spent in about
10 harvests); a tired field grows its crop slower (a spent one 2.5x as long), gives one seed instead of 1-2 from poor
on, and a spent one gives its wheat half the time. Left bare, a field rests a step a game day; a lump of coal used on
a tired field (ash) makes it rich at once. The sign: the farmland pales to a dusty tan as it tires. In a cold land's
winter (under -3 C) the ground is frozen: the hoe and seeds are refused (a dull knock, "THE GROUND IS FROZEN") and
crops wait for the thaw (build/soil; trail TK_CROP: each harvest with the soil's state, each rest, ash, refusal).

Water by the weather and the moon (climate.c, world.c, milestone 16): a river's reach (64 blocks) rises over its
low banks after wet days (the soil's past 3 days of rain) and falls off its shallow bed in a dry spell. Risen, it floods a field at its banks' height within 8 blocks along open low ground: the crops stop and drown, one in 400 s (real wheat dies in 3-5 days under water); a dyke (anything solid a block over that ground) or a field a block higher keeps them (build/chain: 4 drowned in 40 minutes on the low farm, 0 behind a dyke, 0 a block higher, 0 with the river at its usual height; trail TK_CROP 6). The tide: on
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
Iron is the top tier on purpose: past it the night does not soften (a hunter reads your light, not your sword), and a town's hunters are the cell's own (their hp by their mass):
the night is won at the mouths, so what grows next is lights, towns and regions, not the sword.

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
  thin grazers, the hungry week after full moon) and its boldness (what the cell inherited, what it learned of your food, less what it learned of harm), holds
  you (70 kg). It watches from 22 blocks, follows at 9 with a growl, and bites no sooner than 3 s later; a light of 4 or more at you sends it off; the moon
  sets its hours (the dark ones before moonrise, else a seventh as often). The signs come before every bite (build/harm).
- **The night is the cells' own.** The Gloom is gone: hunters come to your food (a town's darkest way, a camp's open crops) by these rules (siege.c).
- **Caves and dens.** A cave's life comes from the sky above it (zones: mouth, roost, deep; dens.c): dens of the land's hunters at wood-edged mouths,
  bats and guano in a roost, pale life (cave crickets, blind white fish, spiders) deep, thin by design. A winter den sleeps, a spring one wakes hungry.
- Found by sight: the album's last entries are these lives (album.c; a find is a life seen close, in front, not behind a block).

## Words on screen
The code keeps its old names; the screen says the plain word. One word means one thing, and `lint-ui.sh`
fails the build if an old word is on screen (words.c's name ideas may use any word).

| Code (files, types) | On screen |
|---|---|
| keep, found a keep, `keep_kind_name` WATCH / GRANARY / MINE / ROAD | TOWN, BUILD a town, GUARD / FARM / MINE / ROAD |
| march, ring, claim, charter, settled; taken (3 held nights) | REGION, CIRCLE, TAKE, MASTER (TO MASTER: the cost), FINISHED; SAFE |
| march rule FEN; the others (ASH DEEP BARE RICH WILD DARK FLOOD) | SWAMP; the same, always with REGION |
| works (a keep's job), store | YOUR TOWNS MAKE, A: SET JOB; STORED, STORAGE |
| siege; a way in and its mouth; a trap, a tame hunter and its job | HUNTERS, PACK, BOLD; WAY, MOUTH; TRAP, TAME, CAT, DOG, MOUSES / WARDS / CARRIES / RESTS (a guard's job: GUARD is a town) |
| a mouth's answer | OPEN, WALL, IRON (its top all GATE), WATER, LIGHT, DOG |
| the book, a held night, the rung | LUCK, YOUR CHOICES, HELD, BITES, EDGE |
| wonder's light (as a place), pillar | WONDER (LIGHT THE NEXT WONDER, WONDERS tab), BEAM; the block itself is still OLD LIGHT |
| travel by light | FAST TRAVEL |
| CRYSTAL GEODE, FROST SHRINE; lands' bloom | CRYSTAL ROCK, ICE PALACE; A TREE OF FLOWERS, NEW FLOWERS AT |
| iron ingot, smelt, spawn, respawn, loot | IRON BAR, MELT, THE START, WAKE UP, OPEN |

## Screens
Entering a world from a menu and leaving it to the title use one animation: the whole screen (panel, logo, HUD) and the sound fade out over 6 frames, a small square of world round you is made under the black (5 blocks out, about 23M instructions), the sound queue topped up first, then it all comes back over 10 frames. The first save and the settings write of a new world wait for the fade-in's middle (a flash erase stops the chip ~45 ms). The world then grows outward ring by ring on the second core while the fade-in plays (the eyes adjusting): the renderer stops its rays at the edge of what is made, the unmade edge reads as a wall, and the window is whole in about 95 frames; walking is held until then and the window then catches up a row a step. Fog hides the unmade edge: the fog's end is the made square's edge and opens with it, then over about 35 frames to the far view's, so the world is not seen to grow. A new world's start place is searched in pieces (400 height reads a frame) while the screen is black, so no frame stalls more than about 100 ms (the one that makes the 5-block square); the fog end moves every frame in quarter blocks (no steps).
All UI goes through the component library (kit.h, src/UI.md). Screens are in menus*.c. PLAN
(the pause menu's main screen) has tabs: PLAN (the player's goal), KEEPS (keeps and marches, works, charters,
the bottleneck line, a region's HELD n OF 3 NIGHTS), LIGHTS, NIGHTS (the book, the town's pack and how many are bold enough, its 8 ways two a line with each one's darkness rank and answer, a region's rule card, the town's tame: A: SET JOB, X: a warding dog's WAY; a guarded town's last night away). Every menu action has a button; menus never need the mouse.

## Measured
- **diary.c**: what each visit was. **tally.c**: what with, counted. **trail.c**: in what order (`TK_*`).
  `build/report` reads them (`--tally`, `--trail`; `--hex` for the Pico's USB dump). Every new feature gets a hook.
- **alloc.c**: which driver a visit leads with, tuned on a model of players; real play decides.

- **Far view (render.c far_trace, world.c far_step; LK_FAR)**: the world no longer ends in sky 20 blocks out. A grid of 28 x 28 cells, one per 4 x 4 blocks round the player (784 B: height, and a kind: grass, sand, snow, dry, cold, lush), is made from the terrain's own formula (no stored blocks), a ring that moves a row or column as you cross a 4-block line and fills 6 cells a frame in the update. A ray that leaves the made window without a hit walks the grid (a DDA, a cell a step; out at once when it climbs above the highest ground) to 56 blocks, and where it meets ground paints that kind's flat colour, lit by the sun and ambient, in the fog: fog now ends at 56 blocks (it starts where it did), so there is no seam but a haze. No trees or blocks in it, by design. The fog end follows it (20 blocks while it is off or filling, 56 when on, a block per 2 frames), so the made edge is never a line against sky. The governor lowers lighting levels first and drops it only when the frame cannot fit at the floor (20 frames), back after 30; while off the update spends nothing on it. `-DLK_FAR=0` and the governor's off state draw today's picture. Measured: build/chunk (every scene has frames that end rays on far ground, the grid is full), build/prof, `./scenes.sh --check`. On the Pico model it is on in 91-98% of scene frames; a real board decides. Since 2026-10-28 the far view reads as land, not flat slabs: a far top is rock only on a slope (a way up and a way down of `FAR_ROCK` or more; sand's hue for sandstone, else stone), and a lush or grass cell may hold a tree crown from a hash of the cell (`LK_FAR_RICH`, 0.1% of a frame, no RAM). Open-day haze closes late and fast (`LK_FOG_AERIAL`: 0.19 at 20 blocks, 0.28 at 30, 0.56 at 45, whole at 56). Textures past 8 blocks read the mean of 2x2 texels (`LK_MIP_T`; the far mip reads two diagonal texels) so they do not sparkle in motion. The outer band of the screen (`LK_FOVEA_R` 30) fills a coarse cell from its corners where four hits have alike depth, except water and swaying plants (`LK_FOVEA_PATCH`): the eye sees little at the edge, and the fill is steady frame to frame (build/flicker: 0.32% of outer pixel-steps shimmer in a 1-degree turn, bound 0.5%). It saves 4 to 11% of drawing instructions in walk, turn and tree. Not yet clean on the Pico model: `make scenes-lk` shows title 1 in 2000 and walkguide 2 in 380 frames over 33.3 ms (master 0 and 0), each under 1 ms over; see HISTORY.md. A centre patch (`LK_FINE`, off by default: on the real board it showed teeth on outlines and only a 5 mm box, HISTORY "A sharp centre patch"; 32 px wide round the crosshair when on) is drawn at one ray per pixel instead of one per 2 x 2, so the place you look at is the sharpest; the governor spends detail by region (`LK_FINE_GOV`): the patch keeps its own resolution step while the rest of the picture coarsens, and a frame that would not fit with the patch drops it for 45 frames before the outer band goes to its coarsest level. It is on in 58-100% of scene frames on the Pico model (still 76%, walk 58%, turn and tree 100%, night 76%), costs 0.3 to 0.7 M instructions a frame at the median and holds the worst p95 at 7.14 M (limit 7.35).

## Budgets (now)
| | Used | Limit | Checked by |
|---|---|---|---|
| RAM | 395,941 B | 409,600 B | every game build (`--ram-check`) |
| World save slot | 3,836 B | 3,840 B (one flash sector) | save.c, `build/marches` |
| Block edits per world | | 16,384 (128 KB) | |
| Frame | real Pico 2 (2026-11-11, bench, full detail, no governor): avg 28.9 ms, worst 41.2 ms, 7.5% of frames over 33.3 ms (band: 1%); QEMU estimate: `make cpu-lk` | 33.3 ms | over |

## Open
- **Climate (climate.c, milestone 14)**: a land's zone is set by geography, as a real one (and moves only with the ages, below): latitude bands along z (2048 blocks equator to equator; a start at a middle latitude), the circulation's wet equator, dry belt, wet middle and dry pole, colder higher up, wetter by the sea, a rain shadow past a range (winds by latitude), warmer slopes facing the equator. Zones: desert, cold, forest, plains (build/climate: shares, belts, altitude, shadow, reach). A zone's edge on the ground is a belt, not a line: near the climate's line the next zone's ground comes in patches about 8 blocks across and single columns, the more the further over, so sand thins into grass over 10-40 blocks (wider where the climate changes slowly) and the snow line breaks into patches; trees stand on a desert's rim's sand, dunes only in the desert's climate, over its rim's grass too, which shows in their hollows (build/climate: about 3 changes of ground for each crossing of the line, a quarter of the ground within 8 blocks the other side's, as much sand as before). What grows on it moves with the world's own year, on game days so it is seen in play: a year is 32 game days (a season 8), begun in the real date's season when the world is made (a reload keeps the world's own, the night sky stays the real date's); the snow line comes down in winter, flowers come with warmth and rain, a desert blooms in a wet year (a 160-game-day cycle, five years as the real one), young trees at a forest's edge; a town's land is tended (more flowers, young trees), a nest's land dies to bare dirt; both grow over the town's first season (8 days, a dawn at a time): the green from 4 blocks round the beacon out to 20, each nest's bare ground from 2 to 5 (an older save's towns and the regions' are grown; the trail logs a town's land grown, TK_LIFE). The far side of an equator has the other season. The year's swing of warmth is Earth's by latitude (half the year's range about 1 C at an equator, 9 at 40 degrees, 15 at 60, 17 near a pole), wider inland than by the sea (Dublin's +-5 against inland Asia's +-18), so a middle latitude's coast has a mild winter and its inland a frozen one (rivers, lakes and the soil freeze there; the start's land freezes under a quarter as much as a cold land's; build/seasons: the swing by latitude, a third or more of the middle latitudes with all four seasons; build/water). The season the land wears (grass and leaves, the music, a photo's) is not the calendar's but the place's own, from its warmth now, by the thermal seasons weather services count (SMHI): winter under 0 C, summer from 10 C, between them spring while the year warms the place and autumn while it cools it, the line crossed only a degree and a half past it (climate.c season_at). It reads the land's warmth, not the column's: the temperature on a 64-block grid blended between its corners, each corner's height the land's round it, so a knoll or a slope under your feet does not turn the whole view; the season moves only as you walk into a warmer or colder land (build/seasons: walking, it never turns and back within 32 blocks; about one change a 1,000 blocks). So a warm lowland stays green through the calendar's autumn, a cold or high land is in winter while the calendar says autumn, and the far side of an equator wears the other season. It is one season for the view, the one where you stand, so it changes as you walk from one land into another (a season for each column would need RAM the board does not have). The trail logs each change with the calendar's season beside it (TK_LEAF); build/seasons checks the rule, the belts (the equator's lowland in summer 97%, most places near a pole have a winter, the start's year 10 days of spring, 12 of summer, 10 of autumn, none of winter), the hemispheres, the order (never backwards, no flicker on the line) and in play (a warm land's tree green and a cooling one's autumn on the same calendar day). Measured: the trail logs each zone walked into, with snow underfoot and the season (TK_ZONE); build/climate checks the year (more snow in winter, the other way past an equator, fewer flowers in winter, a desert blooms in wet years only). Weather: fronts about 128 blocks across drift on the latitude's wind, so rain is seen coming; more on wet land, seldom on a desert, snow where it is cold now; the first day is clear. Rain falls only from a cloud you see, as in real life: clouds drift in the sky (a layer at height 100, on the same wind as the fronts) and a front is its cloud first: a grey bank comes over before its rain, thickest and darkest where it rains (the sky all grey cloud then), its edge thinning; fair weather has small white cumulus, more over wet land (the land's water rising into them), never thick enough to rain; a cloud's shadow darkens the sunlit ground under it as it passes (about a quarter darker; build/climate: rain never falls from a thin cloud, cloud that hides the sun over 34% of the land's hours, a rain's cloud overhead an hour before it in 9 of 10 starts; build/whole: under rain the sky's colour is a tenth of a clear sky's, a shadow's ground 73% as bright). Clouds come in the ten real kinds, and the kind changes with the weather, the land and the hour, never fixed: ahead of a front its cloud comes as the real warm front's, high wisps (cirrus) or ripples (cirrocumulus) first, then a white veil (cirrostratus, with a 22-degree ring round the sun or a bright moon), a grey sheet that dims the sun (altostratus), then the dark rain cloud (nimbostratus), or on warm land in the afternoon a thunderhead (cumulonimbus) instead; in fair weather puffs of cumulus grow with the day's heat, grey lumps (stratocumulus) at dusk, night and in the cold, a low grey sheet (stratus) at dawn over wet land, and patches of altocumulus on a field of their own. Each kind has its own look (cover, grey and texture: strands, grains, veil, rolls, sheet, puffs) and one fades into the next across the sky; the map is made again each half hour, each patch turning at its own time (build/climate: rain only from nimbostratus or a thunderhead; an hour before rain altostratus or thicker 71%, a veil or thicker 84%; cumulus afternoon over morning over night; stratus only at dawn, thunderheads only where warm; every kind 1.5% of hours or more, 9 in 10 places see 8 kinds or more in 60 days). The trail logs each change of the kind overhead (TK_SKY). Under a front in the open the sky greys, rain or snow falls in the world, as Minecraft's: drops (two to a block column within 8 blocks, as many as the front is heavy) come down from 12 blocks over you, slanted by the wind, and each one that reaches the ground splashes on the top of what is under it; they are seen only where no solid block is between them and your eye, so a hill or a roof hides the ones behind it and you see them falling outside from under a roof (in a cave none); rain sounds (snow hushes the birds). Under a cloud's shadow a torch fills the shade back in (3 in 4 of its light added, up to full day), so a lit spot stays bright under a passing cloud. The trail logs each change of weather (clear, rain, snow, or a front's cloud overhead with no rain yet) and whether under cover (TK_WEATHER); build/climate checks it (wet 6-22% of the time on land, a desert a quarter of a forest's or less, a spell 2-8 game hours, fronts come from upwind); build/keeps checks a town's land greener and its nests' land bare, only round the beacon the day it is founded and all of it a season on. Open: whether the change is noticed, and rain's cost on the board (the view redraws every frame while it falls, as when walking), are unplayed.
- **Plants (climate.c, milestone 16 step 8)**: under a tree's crown the grass thins, as on a real wood's floor, where a closed canopy lets through a tenth of the light or less: a quarter of the ground under a crown is bare soil, half under a thick one, in patches; no flowers and no young trees grow there (they come at the wood's sunny edge, so a forest grows outward). build/plants: 39% of the ground under crowns bare, none with a flower, against 2% in the open with its flowers. A field left goes wild: back after world years away, the player's bare soil has grassed over and then young trees come up on about one cell in 6, 1.5% a year in plains and 4% in a forest's climate after the grass's first year, so a field left 10 years in a forest's climate is a young wood, as an old field's succession runs (build/plants: 153 young trees on 3,906 cells left 10 years, the model 140, none after one; trail TK_WILD). Bees: flowers within 4 blocks of a field give it a tenth more wheat (1 harvest in 8 gives one more), as a wildflower strip by real wheat does through the insects it keeps; shown first as bees, gold motes over a field's flowers by a warm day (from about 6 C, not in the rain), none over flowers with no field by them (build/plants: 440 wheat from 400 harvests by flowers against 400 without, a bee in view a third of the time; trail TK_CROP marks a harvest by flowers and the bees' extra). Not built: mushrooms in wet dark places (no block for them yet).
- **The long chains (milestone 16, WORLD.md section 6)**: each link of five chains is a step of play or of the world, checked end to end in the game by build/chain: a drought's dry grass, lightning, the fire on the wind, smoke, the animals' flight, the bare burn, the grass, the grazers and owls back; rain, the river up, the low field's crops drowned, a dyke or a higher field; winter's river ice, crossed, slippery, thin near the thaw, the night's cold, a fire and a roof; the full moon's light, one Gloom fewer, the grazers out; the same crop tiring the soil, less wheat and slower, rest or ash.
- **Lightning and thunder (storm.c, milestone 16 step 4)**: a bolt comes only out of a thunderhead (cumulonimbus), twice a second a place in the sky 40 m to 9 km away is tried (a block is a metre) and a cell flashes about every 10 s. You see it at once: 1 to 4 strokes a tenth of a second apart, bright within 500 m and fainter with distance (15 of 255 at 8 km), a third through a roof, none in a cave; it lifts the daylight and bleaches the sky. You hear it late, 3 s a kilometre (340 m/s), lower and softer the further off, and a far one comes in two parts (the channel is long). A bolt inside the window strikes the tallest thing within 5 blocks, a conductor (metal, water) counting as higher, you too if you stand highest in the open (a direct hit takes 16 of 20, and one time in four the heart stops: real strikes kill 10 to 30 in 100); beside it the ground current falls with the square of the distance (40 at the mark, 20 at 2 blocks, 12 at 3, 4 at 6, 1 at 9, none at 14), in water it reaches 20. The same current shocks every animal on the ground: a wild one within 3 blocks dies of it, one further is shaken, a pet is stunned and never killed. A struck log is blasted off its trunk (the sap boils; planks too) and the splinters light what is beside it; a struck rock cracks to cobble, cobble to gravel; green grass is scorched to dirt, but grass in a drought (the soil as dry as wilts a crop) catches like a plant. What burns catches by its own heat, the rain and a wet year against it (leaves 30 of 40 dry, 9 of 40 in a downpour); a fire is a lit block that spreads to what burns (up best, with the wind at twice the odds, against it at half; over grass a step up or down), goes out in a downpour, puffs smoke that leans downwind, and leaves the material's ash; burnt grass is bare earth that the grass takes back from its edge in about a game day (build/chain: a bolt on a dry field burns 436 of 2,025 blocks, 396 downwind of the strike against 32 upwind, the green field 0; 90% green again in 1.2 game days); sand struck fuses to glass. build/storm checks each.
- **The living world (milestone 15)**: nothing in nature is fixed; each layer changes at its own pace, compressed so each is seen at its own scale, as a pure function of the place and the world's day (nothing saved; a column is made again when the day turns, 12 columns a frame (a row in four frames, the whole window in about 200), and the player's blocks always win). Trees (world.c): one per 6x6 cell at a time lives 24-48 game days (sapling, young with a small crown, grown, old with a thinning crown), then stands dead, falls into a 3-long log lying along its fall (its rings at the ends) on a bed of soil, and the next comes up, most often at a new spot in the cell; a grown tree takes its place's form, as real woods do: the cold's is a conifer, a tall trunk under a cone of rings wide and narrow by turns that sheds snow (spruce), dry land's at a desert's rim a short trunk under one flat, wide crown (acacia), a wet wood's two blocks taller with a deeper crown, the plains' as before; and each grown tree is shaped by its world, as a real one is (world.c tree_plan, build/trees over 6,000 trees): by its neighbours, a tree alone grows a wide crown low down on a short trunk and a broadleaf alone forks into limbs under it, each a pole thinner than a block that steps out and up and thins as it goes (from half a block at the trunk to a quarter at its tip, a giant's an eighth more; a trunk whole at its foot and thinning above its fork, as a real stem is no narrower than its branches together), drawn as round poles joined to each other (a block's spare bits hold the branch's width; it stands and blocks as a whole block), and the leaves on them are clumps, not a wall: where a leaf block's picture has a gap between leaves (a fifth of each face) the eye sees through into the crown, to the leaves behind, a limb or the sky, so a crown's edge is ragged and its trunk shows inside, each branch running on into its leaves as a twig half its width (only the drawing: a leaf block still stands, blocks light and is mined whole), while in a wood the shade has pruned the lower half of the trunk bare and the crown is a third narrower on one stem (alone 6.3 blocks wide, its crown 85% of its height; a wood's 4.7 and 45%; real: crowns under 40% of the height in closed stands, 60-90% in the open); a broadleaf's crown is an egg, widest above its middle, a conifer's a cone of whorls widest low down (to the ground alone), a snowy cold's a narrow spire (subalpine fir), dry land's a flat umbrella on two limbs (acacia); by its water, taller where the land is wetter or a shore is near (the rank correlation of height and moisture 0.77; real heights follow the water balance); by the cold, shorter toward the tree line and at it a low mat no more than 3 high (krummholz); by the wind, a tree alone or at an edge on a crest over the land upwind or by the windward sea grows its leaves downwind only and a quarter shorter (a flag tree); by light, a crown leans a block into a gap beside it (every tree with two more neighbours one side than the other); by age, about 1 in 10 big broadleaves away from a closed wood is a giant on a 2x2 trunk (a wet wood's with buttress fins), and some old ones are stag-headed (a dead top over a thinning crown); the cone's lowest ring is above head height in a wood, so creatures walk under it; build/trees checks each of these against its band, no wood cut off at the reach and 134 different outlines; a cell's start is its own, so a wood is of every age (build/climate: the shares of each age as the model's, the wood as thick at the end as at the start). A trunk spot under a block the player put (a roof) grows none; chopped wood stays chopped (build/keeps). Fire (climate.c): a 64-block patch has one chance a world year, late in its summer, by its fuel and dryness as real lands' fire-return intervals (a spot burns every 8 years on a grassland, about 95 in a wet forest, 50 in the cold, never on a desert), most in the dry years, never on a town's land; a burn is a ragged round of 18-31 blocks: the ground lies black 3 days, its trees stand dead 3 and lie fallen 3, then a young wood comes up all at once, and flowers come thick, thinning over the 40 days after as the land fills; on the fire's day smoke rises from its land (a dead creature's grey puffs, leaning downwind; thinner the next day), seen up to 40 blocks off before the land is walked, and from afar (within about 3 patches, 190 blocks) its column stands over the sky, grey lit by the day, leaning downwind and widening as it rises, its top thinning out (thinner the day after; build/whole: from 100 blocks about 4,000 sky pixels on its day, a tenth of that the day after, none 3 days on); in its 5th-6th year the fire's wood mixes back into the wild's a tree at a time (build/climate: 31 puffs in 10 s near a fire on its day, 11 the next, none after; at most a fifth of a burn's trees change on one day). A fire, once burnt, stays burnt: its chance is judged by the climate of its own day, not today's. Creatures (mobs.c): a wild bunny or boar has a year; in spring one mother in two has a young at her side (one in four in summer, none after), smaller, higher-voiced, half the meat, that keeps to her and is grown by autumn; fewer are out as the year turns (3 in spring and summer, 2 in autumn, 1 in winter, 2 more on a town's land), and a grown one grows old (one a minute in 30 in winter, one in 200 the rest of the year): its coat greys, it walks at half pace and rests two times in three, and within minutes (one in 4 a minute, one in 2 in winter; seen old 3-5 minutes) it dies of its age, a low last sound and lying down slowly over 3 s, then the puff, no red (build/pets). The land (world.c, climate.c): a desert's dunes, sand 0-3 blocks over a quarter of its land in ridges across the wind, walk downwind a block every 2 days (their own length in a world year); the sea stands over the lowest shore in a wet year's spring and lays its shallowest floor bare in a dry year's summer and autumn (a sand flat at the water's level); water as made is still: no air at its level beside it (a cave does not open beside the sea), so it never moves until the player wakes it (build/climate); a coast within two blocks of the sea wears back or builds out by up to two, by a field that turns over twice a world decade, so a shore column moves about twice a decade and as often back as out (build/climate). Rivers (world.c): a river winds from inland to the sea, 2-4 blocks to each side (wider toward the coast), its water at the sea's level in a V valley cut down to it, about 1 in 40 of the land, one within about 250 blocks of a start; a desert's river is a dry sand wadi that runs in a wet spring, a cold one is ice where snow lies (build/climate; build/whole sees it from its bank). Ice is slippery underfoot, as Minecraft's (keeps 89% of the pace a tick, pushes as much less): the same top pace, slow to start and to stop, on for about 1.7 blocks when let go at a walk (stone 0.06; build/whole). The ages (climate.c): one long swing of 2560 game days (80 world years) moves the warmth by 14 and the rain by 40, warm and wet first, then cold and dry: at the warm peak the deserts' rims green (19% of land to 10%, as the green Sahara), the cold draws back and trees climb; at the cold peak deserts widen (24%), the cold spreads, ice caps of 1-3 blocks spread from a tenth of the land to a fifth (the last ice age: a quarter), the tree line comes down, and frost breaks steep high faces into gravel scree; what the land was made with (a wonder's place, the start) keeps the made climate (build/climate). Where the land made again rises into the player, they stand on top of it (build/keeps). Measured: the trail logs wood taken from a wild tree with its age and form, and its shape (alone, edge, wood or tree line; giant, flag, leaning, stag-headed, spire: TK_TREE), each walk into a fire's land, black or in flower, each fire's smoke come in reach, each young one born, wild one grown old and wild one dead of its age near the player, and each walk onto a flooded shore, a bare sea floor, a dune, a coast that moved, an ice cap, scree or a river's valley, and each return after world years away (TK_LIFE). Time away (world.c): for each 4 real weeks between visits nature runs on a whole world year (20 at most a return; whole years, so the season stays where play left it), so the woods, dunes, coasts and the ages have moved when the player comes back; and the wild comes over what they made: bare soil they left (dirt, farmland with nothing on it) grasses over in its first year (80%), their cobble takes moss as damp as the land is (a quarter a year on plains, 40% in a forest, 15% in the cold, never in a desert). No word says so: the green walls are the sign (build/climate). The land's look (climate.c, render_tex.c): blocks wear their conditions, as real ones do: grass and leaves take a place's climate (dry land's grass cures gold, more in a dry year; the cold's is dark and blue-green; a wet land's deep green; picked a column at a time with a grain, so a zone's edge is a belt), a fire's black ground is ash, a dead tree's wood (standing snag or fallen log) is bleached grey, a burnt one's charred black; stone and cobble are mossed on wet land, sun-warmed tan on dry, blue-grey with pale lichen in the cold; winter's snow lies by the climate (none on a dry land's grass and leaves, more in the cold); water takes the climate too, as real water's colour is what is in it and under it: clear turquoise on dry land (the sand shows deeper through it), a darker deep blue in the cold, green-brown and murkier on wet land, one colour over a reach of water (no grain: the change is one front); the soil keeps the past days' rain, as real grass greens within days of rain and cures in a dry spell: the share of the last 3 days' hours it rained against the place's usual share moves its grass and leaves a look greener or drier (worked out on a 32-block grid at the day's start, blended between; the land's looks as a whole unchanged; build/climate: 3 days of rain 15 points over a place's usual leave it wetter 75%+ of the time, 3 dry days where it often rains drier 70%+, 3-15% of columns turn in a day; the trail logs walking onto land green from rain or cured by a dry spell, TK_LIFE); the soil's water is a crop's too (world.c): in a drought (15 points under the usual) a crop grows at half pace and in a deep one (25 under) a young crop wilts back a stage, unless water lies within 4 blocks (irrigation, as real fields are watered); in soaked ground (25 over) it grows at half pace and a ripe crop rots back (about 1 in 10 a minute), as real crops drown in waterlogged soil; rain falling on it grows it half again as fast (build/wonders, on dry ground away from water: a deep drought 3x as long to ripen, irrigated as usual, soaked 2.5-4x; the trail logs each crop wilted or rotted, TK_CROP); rain soaks the open land (what is under the sky, not a cave or under a roof) in seconds, drawn about 28% darker as wet soil and stone are, and it dries over a minute; snow does not wet it. No block id is spent: a look is a recoloured copy of the block's palette, picked per column when it is drawn (build/whole: each look's colour against the made one; the window's looks are the climate's).
- **Corners (render.c shade)**: within 4 blocks of the eye a block's face is darker toward a corner where blocks meet (ambient occlusion: a shut corner takes up to 47% of the light, fading out toward 4 blocks), so the faces read as shapes up close; not in the dark (build/craft keeps midnight grass seen). Cost +2.5% a frame (make cpu-lk).
- **Grown textures (grow.c, render.c color)**: the natural blocks (grass, dirt, stone, sand, gravel, bedrock, leaves, logs) are not drawn pictures: at start each grows a 16x16 tile (a texel is 6.25 cm, Minecraft's density, the most the 160x120 view shows) by the process that makes the real material. Grass: tussocks on a jittered grid, each its own vigour, bare soil between them, cured tips in autumn, flowers in spring, snow in the hollows in winter; its side a turf fringe over topsoil and subsoil. Dirt: humus mottle and pebbles lit on top. Stone: beds 3-6 texels thick, each its own tone, bedding planes weathered back in runs, joints a bed or two apart that end or jog, a shadow under each crack and a lit lip over it. Sand: ripples grown by hopping grains (Nishimori and Ouchi), crests across the wind, dark grains in the troughs. Gravel: packed stones (a Poisson disc) of four rocks. Bedrock: crushed blocks with wide seams. Leaves: each leaf its own shade and, in autumn, its own colour. Bark: fissures grown up the trunk (they drift, rarely close, a new one opens where a plate is wide). A log's end: year rings, wide in wet years and narrow in droughts, heartwood, sapwood, bark and a drying crack. The tiles wrap and are laid by the world, not by the block: each half-block patch reads from its own place in the tile (beds run on across a cliff, ripples across a beach), so no 1x1 grid shows; an edge shows only where the shape turns (light, corners). A land's look goes by where a texel is, not a share of the palette: wet rock has moss in its cracks, cold rock pale lichen on its lips, wet bark moss in its fissures, a dry land's grass cured at the tips. A face's light is folded into its shade at draw time (sides lean blue). Cost: no RAM (a block's 256 bytes, the lying logs' two tiles hold the log's ends and grass's sides), +0.6% CPU a frame (make cpu-lk). build/tiles checks each tile shows what grew it, and fails with the cause switched off; `build/tiles FILE.ppm [SEASON]` draws them all. Made things (planks, cobble, bricks) and ores keep their 8x8 block, as real boards and bricks show theirs.
- **Light's colour (render.c moon_add, fire_add, sun_add)**: shade below full light is not grey: where the sky gives the light (night, shadow) a little blue is added (moonlight), where a torch, placed or in the hand, is the brighter light a little orange (firelight), so a torch at night lights warm ground, not a brighter blue one. A low sun (under 30 degrees, sky.c sun_refresh's sun_warm) is a second, warmer light: where a face squares toward it (n·sun over 1/4, no torch, not the cloud's or the march's shade) the gold of sun_add takes the firelight's seat — a golden morning side and a cool blue side, gone at noon, when the day's light is white again; no mark in the view's key, so the per-pixel grid dithers the seam between them (the dot was already there for the shadow's march, so the gold costs a compare a sample). Where no light reaches (level 0: no torch, no sky) nothing is added, so a closed room or a cave at night is dark, not navy; a grown block's side leans blue most at half light, little in the dark. The add is by the pixel's brightness, for every step of it (a corner's shade or a grown face's light falls between the light levels' steps). build/craft: midnight stone leans 8 or more bluer by the moon than in a torch's dim edge, where it is warmer than blue. A closed stone room at midnight: its walls 6 or less bluer than red (the old render: red 11, blue 67).
- **The sun's cast shadow (render.c shade, sky.c sun_refresh)**: while the sun is up (a cloud's own shade takes this face first, with the torch in it filling back in) and a face stands before a cell the sky lights to its full level, a march steps from the face's source toward the sun: four steps of 0.8 of a block, then each of the next two 2.4 times further, last past 24 blocks. The sun is half a degree wide — near a point light — so a hair's gap of ray beside a block takes its light whole, and a march whose steps grow cannot miss such a gap: the near steps find a trunk's shade, the far steps a ridge's (the reading behind soft signed-distance shadows, applied to a point light in a voxel march, where no signed distance is needed for that). A shadowed face keeps 6 in 10 of its light (SUN_K, 150 of 256); the shadow is its own mark (key bit 27), so the view's per-pixel grid never blends it into a lit cell — at the edge the nearer lit cell shows instead, as the dither of the corner shade does between steps. Night casts none (the moon's hour stays the Gloom's: the dark that breeds is not carved up). Not on a planted cross's picture, not where a torch lights the cell, not under the sky's light level. Measured on the Pico model under QEMU (600 scripted frames, toolchain 15.2.rel1): +3.3% of a frame on the average, +9.2% on the worst, against no march; headless-lk: 3,000 frames, the dirty rects the same as a full render, RAM unchanged.
- **Open in the land**: gems have one sink (the beacon); food, HOE, DOOR, bricks and paints feed no goal; pets do not touch the night (the moon does: Moonlight above). PLAN.md 16.2 lists them with fills; none is built.
- **Frame governor (render.c, board builds)**: on the board the picture coarsens on heavy frames (lighting detail first, then resolution) to hold 30 fps at 250 MHz; at rest it is full (PICO.md).
- **First real board run (2026-11-11, a Pico 2, USB only)**: the benchmark ran: 599 frames, avg 28.9 ms, worst 41.2 ms, 45 over 33.3 ms (7.5%, none over 66.6 ms), 2.29 cycles per QEMU instruction. It fails the 1% band at full detail. Not measured on a board: the screen, audio, input, WiFi, and real play with the frame governor on (HISTORY.md, "The first real board run").
- **The skill band**: gut 50.9 against planner 216 in the marches model, a skill share of 0.24.
## Blocks follow their place
A block is its material plus the state of its spot, not one fixed picture. A column's look (grass and leaves: dry, cold, lush) comes from its climate and, in a neutral land, from the spot: lush within 4 blocks of water, cold more than 22 blocks above the sea. Living wood is dark and mossy in wet or cold land; soil is pale dry or dark damp; sand is bright dry, grey cold, dark wet; autumn leaves blaze in a wet land, dull in a dry one, and a cold land's conifers stay green. The sound follows the same state, by the process that makes it (SOUNDS.md, The ground and the water): each ground has its own step, dig and break (grass, soil, sand, gravel, snow, stone, wood, leaves, ice); rain or a wet land adds a film of small bubbles, a soaked one squelches as mud, a dry land and autumn's leaves crackle, frost hardens and brightens, ten degrees under freezing snow squeaks, wood rings longer dry and shorter wet, a snag's dead wood hardly rings, lying snow is stepped on as snow. Water sounds by its depth and the speed: a splash duller and with bigger bubbles the deeper, louder the faster; a swim stroke every 0.75 s, dull with the ear under; running water near (a river by its depth and flood, water spreading or falling) is a held bed like rain, and the shore's wave laps only by still water. Checks: build/sound (each state in its loudness band; 14 causes each move their sound their way, and all fail with the state ignored). Water's tint counts water columns only. Checks: build/whole (look and autumn bands).

- **Real play only, learned by playing**: whether a new player finds the use mark, recipes, trails, eggs and the
  old pit without the cut text; the time to each first (the trail has it); whether 10 minutes (goals) and 3 minutes
  (a wonder's arrow) are the right stuck timers.
- **Real play only**: whether a march's rules feel new or like a reskin; the allocator's judge; balance and pacing.
- Tally counters for marches (only the trail has them now).
- An artist's hand on the art; a trademark check on the name; button remapping; text size on the real screen.
- Two players (local, Pico 2 W): later.
- The card game (games/cards/) follows the current game; rebuild it when the game changes.
