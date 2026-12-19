/*
 * hal_report_trail.c - build/report --trail: the trail (src/trail.c) read in
 * order. The last visits as timelines (runs of the same event folded: MINE DIRT x12),
 * what follows what (and the seconds between), each time the inventory opened (what
 * was done in it, how long), what a craft led to, how visits end, and the systems
 * reached per visit. Counts say how much; this says in what order, which is what a
 * prediction (the recipe likely next, the slot likely wanted) would learn from.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "lightkeep.h"

size_t read_blob(const char *path, bool hex, uint8_t *buf, size_t cap);   /* hal_report.c */
int    pct(unsigned a, unsigned b);
int    cmp_int(const void *a, const void *b);
extern const char *const scr_name[], *const hc_name[NHC], *const kind_name[8];

static const char *const tk_name[NTK] = {"-", "VISIT", "END", "mined", "placed", "crafted", "nothing to craft", "lost (bag full)",
    "ate", "broke", "opened", "back from", "hotbar", "went idle", "hurt by", "died to", "defeated", "tamed", "goal", "find",
    "photo asked done", "light lit", "arrived at a wonder", "land in bloom", "trip by light", "plan made", "plan done", "slept",
    "arrow set", "setting changed", "trashed", "sorted the bag", "pet grew closer", "pet did", "founded a keep", "set a keep's work", "claimed a march, ring",
    "mastered a march, ring", "night", "scouted the", "mouth changed:", "took a region, ring", "in a region:", "trap caught", "guarded", "stuck, then", "a gate held", "crossed a region edge into ring", "walked into", "the weather turned to", "nature:", "a crop", "the sky:", "your body:", "the wild:", "the land shows", "small life:", "wood from a tree", "walked by", "a herd came out:", "picked a wild", "its colours:", "food signs:", "fishing:", "worms:", "frogs:", "bats:", "water life:", "store:", "cave:", "slot:", "hunter:", "web:", "save:", "hotel creature", "hotel night:", "hotel flow:", "hint"};
static const char *const end_name[] = {"power", "goodbye card", "time limit", "title", "window closed"};

typedef struct { trail_ev_t e; int n; } run_t;            /* an event and how many times in a row */
typedef struct { int from, to; uint32_t seq; } visit_t;    /* runs [from, to) */

static trail_ev_t E[TRAIL_CAP];
static run_t      R[TRAIL_CAP];
static visit_t    VI[TRAIL_CAP / 2];
static int        ne, nr, nvi;

static bool has_item(int k) { return k == TK_MINE || k == TK_PLACE || k == TK_CRAFT || k == TK_CRAFT_NONE || k == TK_LOST || k == TK_EAT || k == TK_BROKE || k == TK_TRASH; }
static bool is_ui(int k) { return k == TK_SCREEN || k == TK_BACK || k == TK_SEL || k == TK_IDLE || k == TK_SETTING || k == TK_SORT || k == TK_TRASH; }

/* TK_HOTELG: a HOTEL night's own events (games/hotel/tools.h GE_*): type in 3 bits, detail above */
static const char *hotel_gname(int a)
{
    static char t[80];
    static const char *const tool[] = {"mirror", "bell", "flask", "warmer", "wedge"}, *const sense[] = {"light", "sound", "smell", "heat"};
    int d = a >> 3;
    switch (a & 7) {
    case 0: snprintf(t, sizeof t, "used the %s, %s", tool[(d / 2) % 5], d & 1 ? "near" : "far"); break;
    case 1: snprintf(t, sizeof t, "probed %s without a tool", sense[d & 3]); break;
    case 2: snprintf(t, sizeof t, "took a thing (%s, worth %d)", sense[d & 3], (d >> 2) + 1); break;
    case 3: snprintf(t, sizeof t, "too heavy to take"); break;
    case 4: snprintf(t, sizeof t, "dropped a thing (%s)", sense[d & 3]); break;
    case 5: snprintf(t, sizeof t, d ? "wedged a room" : "took the wedge back"); break;
    case 6: snprintf(t, sizeof t, "%s at floor %d", (const char *const[]){"dawn, not sheltered", "dawn, sheltered", "caught", "the roof"}[d & 3], (d >> 2) + 1); break;
    default: snprintf(t, sizeof t, "learned a creature's %s", sense[d & 3]); break;
    }
    return t;
}

static const char *what(trail_ev_t e, char *b, size_t n)
{
    int k = e.kind < NTK ? e.kind : 0, a = e.arg;
    if (has_item(k)) snprintf(b, n, "%s %s", tk_name[k], a < NITEM ? items[a].name : "?");
    else if (k == TK_SCREEN || k == TK_BACK) snprintf(b, n, "%s %s", tk_name[k], a <= SC_ROOF ? scr_name[a] : "?");
    else if (k == TK_SEL) snprintf(b, n, "hotbar slot %d", a + 1);
    else if (k == TK_HURT || k == TK_DIED) snprintf(b, n, "%s %s%s%s", tk_name[k], (a & 0x3f) < NHC ? hc_name[a & 0x3f] : (a & 0x3f) == HC_COLD ? "cold" : "?",
                                                     a & TW_UNDER ? ", underground" : "", a & TW_NIGHT ? ", at night" : "");
    else if (k == TK_TAME && a & 128) snprintf(b, n, "%s %s", a & 64 ? "climbed out of a trap:" : "tamed a raider:", (const char *const[]){"HUNTER", "HULK", "SWIMMER", "HULK-SWIMMER", "SHADE", "HULK-SHADE", "SWIMMER-SHADE", "ALL THREE"}[a & 7]);
    else if (k == TK_STUCK) snprintf(b, n, "%s %s", tk_name[k], (const char *const[]){"a raider skipped over it", "a raider set on the ground", "a raider walled in, gone", "(old) a Gloom stepped aside", "(old) a Gloom searched a way", "(old) a Gloom found no way"}[a < 6 ? a : 0]);
    else if (k == TK_WEATHER) snprintf(b, n, "%s %s%s%s", tk_name[k], (const char *const[]){"clear", "rain", "snow", "a front's cloud over, dry"}[a & 3], a >> 2 & 1 ? " (under cover)" : "", a >> 3 & 1 ? " in a fog" : "");
    else if (k == TK_LIFE && (a & 7) == LF_BURN) snprintf(b, n, "%s %s", tk_name[k], (const char *const[]){"walked into a fire's land, black", "walked into a fire's land, in flower", "a fire's smoke in reach, its day", "a fire's smoke in reach, the day after"}[a >> 3 & 3]);
    else if (k == TK_LIFE && (a & 7) == LF_LAND) snprintf(b, n, "%s walked onto %s", tk_name[k], (const char *const[]){"a flooded shore", "a bare sea floor", "a dune", "a coast that moved", "an ice cap", "scree", "a river's valley", "land green from the past days' rain", "land cured by a dry spell", "a land grazed bare", "a wood in fruit (mushrooms)", "a thicket (scrub)", "?"}[(a >> 3 & 15) > 11 ? 12 : a >> 3 & 15]);
    else if (k == TK_SKY) snprintf(b, n, "%s %s", tk_name[k], a == SKY_BOW ? "a rainbow after the rain" : a == SKY_ECL_MOON ? "an eclipse of the moon" : a == SKY_ECL_SUN ? "an eclipse of the sun" : a == SKY_AURORA ? "the northern lights" : a < NCK ? (const char *const[]){"clear", "cirrus", "cirrocumulus", "cirrostratus", "altocumulus", "altostratus", "nimbostratus", "stratocumulus", "stratus", "cumulus", "cumulonimbus"}[a] : "?");
    else if (k == TK_BODY) snprintf(b, n, "%s %s%s%s%s%s", tk_name[k], (const char *const[]){"well", "chilled", "cold", "?"}[a & 3], a & 4 ? ", wet" : "",
                                     a & 8 ? ", under a roof" : "", a & 16 ? ", by a fire" : "", a & 32 ? ", in the wind" : "");
    else if (k == TK_SMALL) snprintf(b, n, "%s %s", tk_name[k], (a & 3) == 1 ? "a bird flew up as you came" : (a & 3) == 2 ? "a flock flew up" : (const char *const[]){"a grazer looked up at you", "a grazer ran from you", "a grazer ran as another ran", "a grazer looked up at birds flying", "a grazer heard the birds scold", "birds scolded a fox", "?", "?"}[a >> 2 & 7]);
    else if (k == TK_SIGN) snprintf(b, n, "%s %s", tk_name[k], (const char *const[]){"?", a & 8 ? "a big grazer's dung" : "a small grazer's pellets", "a fox's scat", a & 8 ? "prints in the snow" : "prints in the mud", "a warren's hole", "a nest", a & 8 ? "a boar a fox caught" : "a bunny a fox caught", "?"}[a & 7]);
    else if (k == TK_HUE) snprintf(b, n, "%s leaves %s, %s", tk_name[k], (const char *const[]){"as made", "blue-grey (dry)", "deep (shade)", "yellow (poor soil)", "red (cold)", "?", "?", "?"}[a & 7],
                                   (const char *const[]){"red flowers", "yellow flowers", "blue flowers", "white flowers", "no flowers", "?", "?", "?"}[a >> 3 & 7]);
    else if (k == TK_FOOD && !(a & 7)) snprintf(b, n, "%s came on, stomach %d", tk_name[k], a >> 3);
    else if (k == TK_FOOD) snprintf(b, n, "%s %s, %d min after they came", tk_name[k], (const char *const[]){"", "an apple", "a mushroom", "meat", "a fish", "gone (fed or food in the bag)", "?", "?"}[a & 7], a >> 3);
    else if (k == TK_FISH) snprintf(b, n, "%s %s, size class %d/8", tk_name[k], (const char *const[]){"cast", "struck too soon, it fled", "struck too late, it let go", "hooked one", "the line snapped", "it threw the hook", "landed one", "fish seen scattered"}[a & 7], (a >> 3) + 1);
    else if (k == TK_HOTELF && (a & 31) == 31) snprintf(b, n, "%s catch line: %s", tk_name[k], (const char *const[]){"it saw the lamp", "it heard the steps", "it smelled you", "it felt the heat"}[a >> 5 & 3]);
    else if (k == TK_HOTELF && (a & 31) == 15) snprintf(b, n, "%s hint shown: %s", tk_name[k], (const char *const[]){"loot is kept at dawn", "the pale light marks the stairs", "?", "?"}[a >> 5 & 3]);
    else if (k == TK_HOTELF) snprintf(b, n, "%s %s", tk_name[k], (const char *const[]){"entered the hotel", "began a new hotel", "picked two tools", "reached the roof", "new hotel from the roof", "team event", "stair gate", "pair fled two lights"}[a & 7]);
    else if (k == TK_HOTELG) snprintf(b, n, "%s %s", tk_name[k], hotel_gname(a));
    else if (k == TK_FROG) snprintf(b, n, "%s %s", tk_name[k], (const char *const[]){"one plopped in as you walked near", "one plopped in as you crept close", "caught one", "one on the hook", "a chorus heard", "tadpoles seen", "?", "?"}[a & 7]);
    else if (k == TK_SLOT) snprintf(b, n, "%s %s (a %s asked, a %s given up)", tk_name[k], a & 1 ? "a grazer in sight sent to cover" : "taken from one out of sight", (const char *const[]){"cover", "far grazer", "grazer", "pet", "hunter", "guard", "?", "?"}[a >> 1 & 7], (const char *const[]){"cover", "far grazer", "grazer", "pet", "hunter", "guard", "?", "?"}[a >> 4 & 7]);
    else if (k == TK_WEB) snprintf(b, n, "%s %s a %s %s web%s%s", tk_name[k], a & 1 ? "walked through" : "walked by", a >> 3 & 1 ? "wood/grass" : "cave", a >> 4 & 1 ? "sheet" : "orb", a >> 2 & 1 ? ", spider at the hub" : "", a >> 5 & 1 ? ", dewy" : "");
    else if (k == TK_SAVE) snprintf(b, n, "%s refused: %s", tk_name[k], (const char *const[]){"an autosave", "the quit", "quit without saving", "?"}[a & 3]);
    else if (k == TK_SLEEP && (a & 3) == 1) snprintf(b, n, "%s a dawn card: %d bites%s%s%s", tk_name[k], a >> 2 & 3, a >> 4 & 1 ? ", a hunter came" : "", a >> 5 & 1 ? ", a crop ripened" : "", a >> 6 & 1 ? ", a crop was lost" : "");
    else if (k == TK_HARM && (a & 7) == 4) snprintf(b, n, "%s night %d%s ended with you alive: %d bites%s", tk_name[k], (a >> 6) + 1, a >> 6 == 3 ? "+" : "", a >> 3 & 3, a >> 5 & 1 ? ", your light drove it off" : "");
    else if (k == TK_HARM) snprintf(b, n, "%s %s (pack of %d%s)", tk_name[k], (const char *const[]){"watched you", "followed you", "bit you", "driven off by your light", "held back by a Gloom", "?", "?", "?"}[a & 7], (a >> 4) + 1, a >> 3 & 1 ? ", moon down" : "");
    else if (k == TK_CAVE && (a & 3) == 0) snprintf(b, n, "%s walked up to a den, its hunter %s", tk_name[k], (const char *const[]){"away", "asleep", "out", "?"}[a >> 2 & 3]);
    else if (k == TK_CAVE && (a & 3) == 1) snprintf(b, n, "%s a den hunter met (%s), %s, class %d/8", tk_name[k], (const char *const[]){"away", "asleep", "out", "?"}[a >> 2 & 3], a >> 4 & 1 ? "it can harm you" : "it cannot harm you", (a >> 5 & 7) + 1);
    else if (k == TK_CAVE && (a & 3) == 3) snprintf(b, n, "%s heard %s in the %s", tk_name[k], (const char *const[]){"a drip", "a cricket's chirps", "the air's hollow tone", "?"}[a >> 2 & 3], (const char *const[]){"open", "mouth", "roost", "deep"}[a >> 4 & 3]);
    else if (k == TK_CAVE) snprintf(b, n, "%s cave life seen: %s in the %s", tk_name[k], (const char *const[]){"a cricket", "a blind fish", "guano life", "?"}[a >> 2 & 3], (const char *const[]){"open", "mouth", "roost", "deep"}[a >> 4 & 3]);
    else if (k == TK_STORE) snprintf(b, n, "%s a mouse came to an open store, %d at the store%s", tk_name[k], a >> 2 & 15, a >> 6 & 1 ? ", a pet in the cell" : "");
    else if (k == TK_HERON) snprintf(b, n, "%s %s", tk_name[k], (const char *const[]){"a heron seen", "a heron flew off as you walked near", "a heron flew off as you crept close", "a heron struck and took a fish", "a crayfish seen", "caught a crayfish", "water striders seen", "a crayfish on the hook", "a dragonfly seen", "a heron croaked", "an otter seen", "an otter dove", "an otter took a fish", "an otter fled", "an otter hauled out to eat", "an otter took your landed fish"}[a & 15]);
    else if (k == TK_BAT && (a & 7) == 0) snprintf(b, n, "%s one came out %s, to %s", tk_name[k], (const char *const[]){"from farther off", "of an old tree", "of a cave mouth", "?"}[a >> 3 & 3], (const char *const[]){"open ground", "water", "a light", "?"}[a >> 5 & 3]);
    else if (k == TK_BAT) snprintf(b, n, "%s %s", tk_name[k], (const char *const[]){"-", "moths came to a light", "one hunting at a light", "a bite where moths fall in", "heard a bat (ticks and wings)", "?", "?", "?"}[a & 7]);
    else if (k == TK_WORM) snprintf(b, n, "%s %s%s", tk_name[k], (const char *const[]){"walked by one up", "picked one up", "dug one up", "one on the hook", "a bird came down to them", "?", "?", "?"}[a & 7], a & 8 ? ", in rain" : "");
    else if (k == TK_PLANT) snprintf(b, n, "%s %s in %s, %d/8 high", tk_name[k], (const char *const[]){"flower", "mushroom", "tall grass", "reed", "fern", "cushion plant", "cactus", "?"}[a & 7], (const char *const[]){"spring", "summer", "autumn", "winter"}[a >> 3 & 3], (a >> 5) + 1);
    else if (k == TK_TREE) snprintf(b, n, "%s %s%s%s%s%s%s", tk_name[k], (const char *const[]){"alone", "at an edge", "in a wood", "at the tree line"}[a & 3], a & 4 ? ", a giant" : "", a & 8 ? ", flagged by the wind" : "", a & 16 ? ", leaning to a gap" : "", a & 32 ? ", stag-headed" : "", a & 64 ? ", a spire" : "");
    else if (k == TK_LEAF) snprintf(b, n, "%s %s (the calendar's %s)%s", tk_name[k], (const char *const[]){"spring", "summer", "autumn", "winter"}[a & 3], (const char *const[]){"spring", "summer", "autumn", "winter"}[a >> 2 & 3], a & 16 ? ", on coming in" : "");
    else if (k == TK_WILD) snprintf(b, n, "%s %s", tk_name[k], (a & 7) == WA_SHELTER ? (a & 64 ? ((a >> 3 & 7) == MOB_BOAR ? "a boar went to rest in cover (the hour)" : "a bunny went to rest in cover (the hour)") : (a >> 3) == MOB_BOAR ? "a boar went under cover from the rain" : "a bunny went under cover from the rain") : (a & 7) == WA_DARK ? "a rainy night" : (a & 7) == WA_MOON ? ((a >> 3) & 1 ? "a full moon: grazers out" : "a new moon: the hungry week") : (a & 7) == WA_FIELD ? "young trees came up on an old field" : (a & 7) == WA_ICE ? "thin ice gave under you" : (a & 7) == WA_MET ? (const char *const[]){"a bunny came near", "a marmot came near", "a gazelle came near", "a deer came near", "a boar came near", "a fox was seen", "a wildcat was seen", "?"}[a >> 5 & 7] : (a & 7) == WA_HUNT ? a & 32 ? (a & 64 ? "a den's cache of meat taken" : "a den's cache left (bag full)") : (const char *const[]){"a fox's dash at a bunny missed", "a fox caught a bunny", "a fox's dash at a boar missed", "a fox caught a boar"}[a >> 3 & 3] : (const char *const[]){"grazers few", "grazers usual", "grazers many", "?"}[a >> 3 & 3]);
    else if (k == TK_CROP) {
        static const char *soil[4] = {"rich", "tired", "poor", "spent"};
        if ((a & 7) == 2) snprintf(b, n, "%s harvested on %s soil%s", tk_name[k], soil[a >> 3 & 3], a & 64 ? ", the bees' extra wheat" : a & 32 ? ", by flowers" : "");
        else snprintf(b, n, "%s %s", tk_name[k], (a & 7) == 1 ? "rotted in soaked ground" : (a & 7) == 3 ? "a bare field rested" : (a & 7) == 4 ? "ash spread on a tired field" : (a & 7) == 5 ? "frozen ground: no hoe, no seed" : (a & 7) == 6 ? "drowned in a river's flood" : "wilted in a drought");
    }
    else if (k == TK_LIFE && (a & 7) == LF_TENDED) snprintf(b, n, "%s a town's land grown green", tk_name[k]);
    else if (k == TK_LIFE && (a & 7) == LF_AWAY) snprintf(b, n, "%s back after %d world years away", tk_name[k], a >> 3);
    else if (k == TK_LIFE && (a & 7) == LF_OLD) snprintf(b, n, "%s a %s near grew old", tk_name[k], a >> 3 == MOB_BOAR ? "boar" : "bunny");
    else if (k == TK_LIFE && (a & 7) >= LF_YOUNG) snprintf(b, n, "%s a %s %s", tk_name[k], a >> 3 == MOB_BOAR ? "boar" : "bunny", (a & 7) == LF_YOUNG ? "born near" : "died of its age");
    else if (k == TK_LIFE) snprintf(b, n, "%s wood from a %s tree", tk_name[k], (const char *const[]){"sapling", "young", "grown", "old", "dead standing", "fallen", "?", "?"}[a >> 3 & 7]);
    else if (k == TK_ZONE) snprintf(b, n, "%s %s%s%s, season %d of 8 (0 deep winter)", tk_name[k], (const char *const[]){"plains", "desert", "cold land", "forest"}[a & 3], a >> 2 & 1 ? " (snow underfoot)" : "", a >> 7 ? " (wet ground)" : "", a >> 3 & 15);
    else if (k == TK_GATE) snprintf(b, n, "%s a %s at the %s mouth: %s", tk_name[k], kind_name[a >> 4 & 7], (const char *const[]){"north", "east", "south", "west"}[a & 3], (const char *const[]){"its wall", "its water", "its light", "?"}[a >> 2 & 3]);
    else if (k == TK_GUARD) snprintf(b, n, "a guarded town's night off-screen: %d bites, %s", a & 127, a >> 7 ? "held" : "not held");
    else if (k == TK_TRAP) snprintf(b, n, "%s %s at the %s", tk_name[k], (const char *const[]){"HUNTER", "HULK", "SWIMMER", "HULK-SWIMMER", "SHADE", "HULK-SHADE", "SWIMMER-SHADE", "ALL THREE"}[a >> 2 & 7], (const char *const[]){"north", "east", "south", "west"}[a & 3]);
    else if (k == TK_KILL || k == TK_TAME) snprintf(b, n, "%s %s", tk_name[k], kind_name[a & 7]);
    else if (k == TK_BOND) snprintf(b, n, "pet %d grew closer: %s", (a & 3) + 1, (const char *const[]){"follows closer", "a trick", "glows at night", "a favourite block"}[a >> 2 & 3]);
    else if (k == TK_PET) snprintf(b, n, "pet %d %s", (a & 3) + 1, (const char *const[]){"did its trick", "rested by its favourite", "dug something up", "heard something"}[a >> 2 & 3]);
    else if (k == TK_WORK && a & 32) snprintf(b, n, "a %s town woke hungry (cold hearth)", a & 64 ? "region" : "home");
    else if (k == TK_WORK && a & 16) snprintf(b, n, "a tame scout's nest: %s", (const char *const[]){"NORTH", "EAST", "SOUTH", "WEST"}[a & 3]);
    else if (k == TK_WORK && a & 8) snprintf(b, n, "a tame creature's job: %s", (const char *const[]){"MINES", "CARRIES", "SCOUTS", "RESTS", "WARDS", "?", "?", "?"}[a & 7]);
    else if (k == TK_WORK) snprintf(b, n, "%s: %s", tk_name[k], a < 3 ? (const char *const[]){"gather", "torches", "lanterns"}[a] : "?");
    else if (k == TK_NIGHT) snprintf(b, n, a & 128 ? "dawn: %d bites" : (a & 127) == 127 ? "night at a camp (food, no town)" : (a & 127) == 126 ? "a raider ate a crop at the camp" : "night at town %d", a & 127);
    else if (k == TK_SCOUT) snprintf(b, n, a & 8 ? "%s nests by a tame SHADE" : a == 4 ? "%s four nests (RICH)" : "%s %s nest", tk_name[k], (const char *const[]){"north", "east", "south", "west"}[a & 3]);
    else if (k == TK_MOUTH) snprintf(b, n, "%s %s %s %s", tk_name[k], (const char *const[]){"north", "east", "south", "west"}[a & 3],
                                     (const char *const[]){"open", "wall", "water", "wall+water (a gate)", "light", "wall+light (a gate)", "water+light (a gate)", "all three (a gate)"}[a >> 2 & 7], a & 64 ? "(a HULK broke it)" : a & 32 ? "at night" : "by day");
    else if (k == TK_RULES) { int at = snprintf(b, n, "%s", tk_name[k]); for (int u = 0; u < 8; u++) if (a >> u & 1) at += snprintf(b + at, (size_t)(n - at), " %s", (const char *const[]){"ASH", "SWAMP", "DEEP", "BARE", "RICH", "WILD", "DARK", "FLOOD"}[u]); }
    else if (k == TK_CLAIM || k == TK_MASTER || k == TK_TAKE) snprintf(b, n, "%s %d", tk_name[k], a);
    else if (k == TK_END) snprintf(b, n, "END (%s)", a <= DE_CLOSED ? end_name[a] : "?");
    else if (k == TK_GOAL || k == TK_FIND || k == TK_ARRIVE || k == TK_LAND || k == TK_ARROW || k == TK_PLAN) snprintf(b, n, "%s %d", tk_name[k], a);
    else snprintf(b, n, "%s", tk_name[k]);
    return b;
}

static int median(int *v, int n) { if (!n) return 0; qsort(v, (size_t)n, sizeof *v, cmp_int); return v[n / 2]; }

static int load(const char *path, bool hex)
{
    static uint8_t buf[sizeof(trail_hdr_t) + sizeof E];
    size_t n = read_blob(path, hex, buf, sizeof buf);
    if (n == (size_t)-1) { perror(path); return -1; }
    trail_hdr_t h;
    if (n < sizeof h) return 0;
    memcpy(&h, buf, sizeof h);
    if (h.magic != TRAIL_MAGIC || h.cap != TRAIL_CAP) { fprintf(stderr, "%s: not a trail\n", path); return -1; }
    uint32_t have = h.next < TRAIL_CAP ? h.next : TRAIL_CAP, first = h.next - have;
    for (uint32_t i = first; i < h.next; i++) {
        size_t off = sizeof h + (size_t)(i % TRAIL_CAP) * sizeof(trail_ev_t);
        if (off + sizeof(trail_ev_t) > n) break;
        memcpy(&E[ne++], buf + off, sizeof(trail_ev_t));
    }
    int s = 0;                                              /* (the ring's oldest visit may have lost its mark: skipped) */
    while (s < ne && E[s].kind != TK_VISIT) s++;
    for (int i = s; i < ne; i++) {                          /* fold runs; a visit per mark (a mark of the same seq: it went on) */
        trail_ev_t e = E[i];
        if (e.kind == TK_VISIT) {
            if (nvi && VI[nvi - 1].seq == e.t) continue;
            if (nvi) VI[nvi - 1].to = nr;
            VI[nvi++] = (visit_t){nr, nr, e.t};
        }
        if (nr && e.kind != TK_VISIT && R[nr - 1].e.kind == e.kind && R[nr - 1].e.arg == e.arg && e.kind != TK_CRAFT) { R[nr - 1].n++; continue; }
        R[nr++] = (run_t){e, 1};
    }
    if (nvi) VI[nvi - 1].to = nr;
    return ne;
}

int trail_report(const char *path, bool hex)
{
    int n = load(path, hex);
    if (n < 0) return 1;
    if (!nvi) { printf("TRAIL: no visits yet (%s)\n", path); return 0; }
    printf("TRAIL: %d events in %d visits (visit %u .. %u)\n", ne, nvi, VI[0].seq, VI[nvi - 1].seq);
    char b[64];

    /* the last visits, as they went */
    for (int v = nvi > 3 ? nvi - 3 : 0; v < nvi; v++) {
        printf("\nVISIT %u\n", VI[v].seq);
        int shown = 0;
        for (int i = VI[v].from + 1; i < VI[v].to; i++, shown++) {
            if (shown == 80) { printf("  ... %d more\n", VI[v].to - i); break; }
            int t = R[i].e.t;
            if (R[i].n > 1) printf("  %2d:%02d  %s x%d\n", t / 60, t % 60, what(R[i].e, b, sizeof b), R[i].n);
            else printf("  %2d:%02d  %s\n", t / 60, t % 60, what(R[i].e, b, sizeof b));
        }
    }

    /* what follows what (by kind; the seconds between) */
    static int cnt[NTK][NTK], gaps[NTK * NTK][64], ng[NTK * NTK];
    for (int v = 0; v < nvi; v++)
        for (int i = VI[v].from + 2; i < VI[v].to; i++) {
            int a = R[i - 1].e.kind, z = R[i].e.kind;
            if (a >= NTK || z >= NTK) continue;
            cnt[a][z]++;
            if (ng[a * NTK + z] < 64) gaps[a * NTK + z][ng[a * NTK + z]++] = R[i].e.t - R[i - 1].e.t;
        }
    printf("\nWHAT FOLLOWS WHAT            then                         times  s between (median)\n");
    for (int shown = 0; shown < 20; shown++) {
        int ba = 0, bz = 0, bn = 0;
        for (int a = 0; a < NTK; a++) for (int z = 0; z < NTK; z++) if (cnt[a][z] > bn) { bn = cnt[a][z]; ba = a; bz = z; }
        if (!bn) break;
        printf("  %-26s %-28s %5d %6d\n", tk_name[ba], tk_name[bz], bn, median(gaps[ba * NTK + bz], ng[ba * NTK + bz]));
        cnt[ba][bz] = 0;
    }

    /* the inventory: each time it opened */
    static int dur[4096], nd;
    int opens = 0, with_craft = 0, crafts = 0, none_first = 0, moves = 0;
    for (int v = 0; v < nvi; v++)
        for (int i = VI[v].from; i < VI[v].to; i++) {
            if (R[i].e.kind != TK_SCREEN || R[i].e.arg != SC_INV) continue;
            opens++;
            int k = 0, j = i + 1, first = -1;
            for (; j < VI[v].to && !(R[j].e.kind == TK_BACK && R[j].e.arg == SC_INV) && R[j].e.kind != TK_SCREEN; j++) {
                if (R[j].e.kind == TK_CRAFT) k++;
                if (first < 0 && (R[j].e.kind == TK_CRAFT || R[j].e.kind == TK_CRAFT_NONE)) first = R[j].e.kind;
                if (R[j].e.kind == TK_TRASH || R[j].e.kind == TK_SORT) moves++;
            }
            if (k) with_craft++;
            crafts += k;
            if (first == TK_CRAFT_NONE) none_first++;
            if (j < VI[v].to && nd < 4096) dur[nd++] = R[j].e.t - R[i].e.t;
        }
    printf("\nTHE INVENTORY      %d opened, %d%% with a craft, %.1f crafts an opening, %d s open (median),\n"
           "                   %d began with nothing to craft, %d sorts and trashes\n",
           opens, pct((unsigned)with_craft, (unsigned)opens), opens ? (double)crafts / opens : 0.0, median(dur, nd), none_first, moves);

    /* what a craft led to: the next thing done in play within 2 min */
    static int nx[NITEM][NTK][2];                           /* [crafted][next kind]: times, same item */
    static int any[NITEM];
    for (int v = 0; v < nvi; v++)
        for (int i = VI[v].from; i < VI[v].to; i++) {
            if (R[i].e.kind != TK_CRAFT || R[i].e.arg >= NITEM) continue;
            int it = R[i].e.arg;
            any[it]++;
            for (int j = i + 1; j < VI[v].to && R[j].e.t - R[i].e.t <= 120; j++) {
                int k = R[j].e.kind;
                if (is_ui(k) || k == TK_CRAFT || k == TK_CRAFT_NONE || k >= NTK) continue;
                nx[it][k][0]++;
                if (R[j].e.arg == it) nx[it][k][1]++;
                break;
            }
        }
    printf("\nAFTER A CRAFT      crafted  then, most often (of those crafts; same item)\n");
    for (int it = 1; it < NITEM; it++) {
        if (!any[it]) continue;
        int bk = 0;
        for (int k = 1; k < NTK; k++) if (nx[it][k][0] > nx[it][bk][0]) bk = k;
        if (nx[it][bk][0]) printf("  %-16s %6d  %s %d (%d the same item)\n", items[it].name, any[it], tk_name[bk], nx[it][bk][0], nx[it][bk][1]);
        else printf("  %-16s %6d  nothing within 2 min\n", items[it].name, any[it]);
    }

    /* how visits end: the last thing done in play */
    static int last[NTK];
    for (int v = 0; v < nvi; v++)
        for (int i = VI[v].to - 1; i > VI[v].from; i--) {
            int k = R[i].e.kind;
            if (k == TK_END || is_ui(k) || k >= NTK) continue;
            last[k]++;
            break;
        }
    printf("\nTHE LAST THING     ");
    for (int k = 0; k < NTK; k++) if (last[k]) printf("%s %d   ", tk_name[k], last[k]);
    printf("\n");

    /* hurts by cause and where: underground or not, day or night */
    static int hw[NHC][4];
    int nh = 0;
    for (int i = 0; i < nr; i++)
        if ((R[i].e.kind == TK_HURT || R[i].e.kind == TK_DIED) && (R[i].e.arg & 0x3f) < NHC) {
            hw[R[i].e.arg & 0x3f][(R[i].e.arg & TW_UNDER ? 2 : 0) + (R[i].e.arg & TW_NIGHT ? 1 : 0)] += R[i].n;
            nh += R[i].n;
        }
    printf("\nHURT WHERE         open by day  open at night  under by day  under at night\n");
    for (int h = 0; h < NHC; h++)
        if (hw[h][0] + hw[h][1] + hw[h][2] + hw[h][3]) printf("  %-16s %11d %14d %13d %15d\n", hc_name[h], hw[h][0], hw[h][1], hw[h][2], hw[h][3]);
    if (!nh) printf("  (no hurts)\n");

    /* the systems reached per visit */
    static const int sys[] = {TK_GOAL, TK_FIND, TK_ASK, TK_LIT, TK_ARRIVE, TK_LAND, TK_ARROW, TK_TRAVEL, TK_PLAN, TK_PLAN_DONE,
                              TK_EAT, TK_SLEEP, TK_SETTING, TK_DIED, TK_TAME, TK_KILL};
    printf("\nSYSTEMS            visits reached  times\n");
    for (unsigned s = 0; s < sizeof sys / sizeof sys[0]; s++) {
        int vis = 0, times = 0;
        for (int v = 0; v < nvi; v++) {
            int t = 0;
            for (int i = VI[v].from; i < VI[v].to; i++) if (R[i].e.kind == sys[s]) t += R[i].n;
            vis += t > 0; times += t;
        }
        printf("  %-20s %3d of %-3d %6d\n", tk_name[sys[s]], vis, nvi, times);
    }
    return 0;
}
