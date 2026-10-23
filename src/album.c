/*
 * album.c - the collection (everything there is to find: items, creatures and
 * places, shown as dark outlines until found), the hats it unlocks, and the
 * short letter codes used to share worlds and race times.
 *
 * The album belongs to the player, not to a world: it lives in the settings
 * (slot 0) and grows across all survival worlds and races. Creative mode does
 * not count, so nothing in it can be skipped.
 */
#define KIT_SCREEN                          /* RGB and raw drawing are off limits here: see UI.md */
#include "kit.h"

#define IT(id) {AL_ITEM, id}
const album_t album[] = {
    IT(LOG), IT(PLANKS), IT(I_STICK), IT(TABLE), IT(SAPLING), IT(I_APPLE), IT(DIRT), IT(I_SEEDS),
    IT(FLOWER_R), IT(FLOWER_Y), IT(FLOWER_B), IT(FLOWER_W), IT(I_PICK1), IT(I_AXE1), IT(I_SHOVEL1),
    IT(I_SWORD1), IT(I_HOE), IT(COBBLE), IT(I_COAL), IT(TORCH), IT(I_PICK2), IT(I_AXE2), IT(I_SHOVEL2),
    IT(I_SWORD2), IT(FURNACE), IT(STONE), IT(SAND), IT(GLASS), IT(LAMP), IT(GRAVEL), IT(SNOW),
    IT(I_RAW_MEAT), IT(I_COOKED_MEAT), IT(I_WHEAT), IT(I_BREAD), IT(IRON_ORE), IT(I_IRON),
    IT(I_PICK3), IT(I_AXE3), IT(I_SHOVEL3), IT(I_SWORD3), IT(STONEBRICK), IT(BRICKS), IT(MOSSY),
    IT(I_GEM), IT(BEACON),
    IT(PAINT0), IT(PAINT0 + 1), IT(PAINT0 + 2), IT(PAINT0 + 3), IT(PAINT0 + 4), IT(PAINT0 + 5),
    IT(PAINT0 + 6), IT(PAINT0 + 7), IT(PAINT0 + 8), IT(PAINT0 + 9), IT(PAINT0 + 10), IT(PAINT0 + 11),
    {AL_MOB, MOB_BOAR}, {AL_MOB, MOB_BUNNY},
    {AL_PLACE, PL_PET}, {AL_PLACE, PL_DUNGEON}, {AL_PLACE, PL_DEEP}, {AL_PLACE, PL_PEAK},
    {AL_PLACE, PL_DESERT}, {AL_PLACE, PL_SEA}, {AL_PLACE, PL_BEACON},
    IT(DOOR), IT(BED),                         /* newer finds go last: a find is its place's bit in the profile */
    {AL_PLACE, PL_ISLAND}, {AL_PLACE, PL_GEODE}, {AL_PLACE, PL_RUIN}, {AL_PLACE, PL_TREE}, {AL_PLACE, PL_TEMPLE},
    {AL_PLACE, PL_SPIRE}, {AL_PLACE, PL_TOWER}, IT(CRYSTAL), IT(SANDSTONE), IT(ICE), IT(SUNSTONE), {AL_MOB, MOB_OWL},
    {AL_PLACE, PL_SPRING}, {AL_PLACE, PL_SUMMER}, {AL_PLACE, PL_AUTUMN}, {AL_PLACE, PL_WINTER},   /* a year of play */
    {AL_PLACE, PL_STAR},                       /* a star that fell at night, found where it landed */
    {AL_PLACE, PL_LAND0}, {AL_PLACE, PL_LAND0 + 1}, {AL_PLACE, PL_LAND0 + 2}, {AL_PLACE, PL_LAND0 + 3},   /* lit lands in bloom */
    {AL_PLACE, PL_LAND0 + 4}, {AL_PLACE, PL_LAND0 + 5}, {AL_PLACE, PL_LAND0 + 6},
    {AL_PLACE, PL_GIFT},                       /* a present that came down by day, opened */
    {AL_MOB, MOB_FOX},                         /* the land's hunter, seen at dusk */
    {AL_LIFE, LV_FROG}, {AL_LIFE, LV_BAT}, {AL_LIFE, LV_MOTH}, {AL_LIFE, LV_DRAGONFLY}, {AL_LIFE, LV_HERON}, {AL_LIFE, LV_MOUSE},
    {AL_LIFE, LV_OTTER}, {AL_LIFE, LV_STRIDER}, {AL_LIFE, LV_CRAYFISH}, {AL_LIFE, LV_WORM}, {AL_LIFE, LV_CRICKET},
    {AL_LIFE, LV_BLIND}, {AL_LIFE, LV_SPIDER}, {AL_LIFE, LV_FISH}, {AL_LIFE, LV_TADPOLE},   /* small life seen close (life_seen): these NLV go last, in LV_ order */
};
const int nalbum = (int)(sizeof album / sizeof album[0]);

_Static_assert(sizeof album / sizeof album[0] <= (ALBUM_WORDS + ALBUM_MORE) * 32, "album bits");

static const char *const place_name[PL_ISLAND] = {
    "A DUNGEON", "THE DEEP CAVES", "A MOUNTAIN TOP", "THE DESERT", "THE DEEP SEA", "A PET FRIEND",
    "THE BEACON'S LIGHT", "SPRING BLOSSOMS", "A SUMMER DAY", "AUTUMN LEAVES", "THE FIRST SNOW", "A FALLEN STAR",
};
static const char *const place_hint[PL_ISLAND] = {
    "OPEN A DUNGEON CHEST", "GO DOWN BELOW LEVEL 12", "STAND ON SNOW", "WALK ON DESERT SAND",
    "SWIM IN DEEP WATER", "FEED A BOAR OR A BUNNY", "LIGHT THE BEACON",
    "PLAY IN SPRING", "PLAY IN SUMMER", "PLAY IN AUTUMN", "PLAY IN WINTER", "OUT AT NIGHT, A STAR MAY FALL: GO SEE",
};
static const uint8_t place_icon[PL_ISLAND] = {MOSSY, GEM_ORE, SNOW, SAND, WATER, 0, BEACON, LEAVES, GRASS, LEAVES, SNOW, CRYSTAL};
_Static_assert(PL_LAND0 == PL_ISLAND + NWK && PL_GIFT == PL_LAND0 + NWK && NPLACE == PL_GIFT + 1, "the wonders, then their lands, then the present");
static const char *place_of(int id) { return id == PL_GIFT ? "A PRESENT" : id >= PL_LAND0 ? land_name[id - PL_LAND0] : id >= PL_ISLAND ? wonder_name[id - PL_ISLAND] : place_name[id]; }
static int place_icon_of(int id) { return id == PL_GIFT ? CHEST : id >= PL_LAND0 ? BLOOM : id >= PL_ISLAND ? wonder_icon[id - PL_ISLAND] : place_icon[id]; }

/* ---------- life seen (LIFE.md 9): found by seeing it close ---------- */

static const char *const life_name[NLV] = {"FROG", "BAT", "MOTH", "DRAGONFLY", "HERON", "MOUSE", "OTTER", "WATER STRIDER", "CRAYFISH", "WORM",
                                           "CAVE CRICKET", "BLIND WHITE FISH", "SPIDER", "FISH", "TADPOLE"};
static const char *const life_hint[NLV] = {
    "ON A POND BANK, WARM AND WET", "AT DUSK, NEAR A CAVE OR AN OLD TREE", "AT A LIGHT ON A WARM NIGHT", "OVER WATER IN THE WARM SUN",
    "BY WATER WITH FISH, AT DAWN", "BY OPEN FOOD, AT NIGHT", "BY A RIVER FULL OF FISH", "ON STILL WATER, WARM AND SUNNY",
    "ON STONES IN CLEAR SHALLOWS", "ON WET GROUND, AFTER RAIN", "DEEP IN A CAVE WITH LIFE", "IN THE DEEP WATER OF A CAVE",
    "A WEB AT A CAVE'S MOUTH", "LOOK INTO CLEAR WATER", "IN A WARM, SHALLOW POND",
};
static const char *const life_art[NLV][16] = {
    {"................", "................", "...oo......oo...", "..osso....osso..", "..oeso....oseo..", ".ommmmmmmmmmmmo.", ".mmmmmmmmmmmmmm.", ".mmmmeeeeeemmmm.", "..mmmmmmmmmmmm..", "..mlmmmmmmmmlm..", ".mmlmmmmmmmmlmm.", ".mmmmmmmmmmmmmm.", "mmm.mmmmmmmm.mmm", "mmm..oooooo..mmm", "oo............oo", "................"},   /* frog */
    {"................", "................", "......h..h......", "h.....hhhh.....h", "hh...hwhhwh...hh", "hhh.hhhhhhhh.hhh", "hhhhhhhhhhhhhhhh", "hhhhhhhhhhhhhhhh", "hh.hhhhhhhhhh.hh", "h..h.hhhhhh.h..h", "...h..hhhh..h...", "................", "................", "................", "................", "................"},   /* bat */
    {"................", ".....d....d.....", "......d..d......", "..nn..dddd..nn..", ".nwwn.dddd.nwwn.", "nwwdwnddddnwdwwn", "nwdwwnnddnnwwdwn", "nwwwwwnnnnwwwwwn", ".nwwwwnnnnwwwwn.", ".nnwwwnnnnwwwnn.", "..nnnnn..nnnnn..", "...nnn....nnn...", "................", "................", "................", "................"},   /* moth */
    {"................", "......eeee......", ".......ff.......", "cccccc.ff.cccccc", "ccccccwffwcccccc", ".cccc..ff..cccc.", "cccccccffccccccc", "cccccc.ff.cccccc", ".ccc...ff...ccc.", ".......ff.......", ".......ff.......", ".......ff.......", ".......ff.......", ".......ee.......", "................", "................"},   /* dragonfly */
    {"................", "...gg...........", "..gegg..........", "sssgg...........", "..gg............", "..gg............", "...gg...........", "...gggg.........", "..ggggggg.......", ".pggggggggk.....", "..pgggggggkk....", "...pppggggk.....", "....ggggk.......", ".....s..s.......", ".....s..s.......", "....ss..ss......"},   /* heron */
    {"................", "................", "................", "................", "....nn..........", "...nqqn.........", "..nnnnnnn.......", ".nnenndnnn......", "nnnnnnnnnnn.....", "qnnnnnnnnnnn....", ".nnnnnnnnnnnn...", "..nnnnnnnnnnnq..", "...dnnnnnndn..q.", "....dd...dd..qq.", "................", "................"},   /* mouse */
    {"................", "................", "................", "................", "................", "...dd...........", "..dddd..........", ".ddedddd........", ".dnnnddddd......", "..nnnddddddd....", "...ddddddddddd..", "....dddddddddddd", "....nndddddddddd", ".....nn.ddd..dd.", "................", "................"},   /* otter */
    {".......kk.......", ".......kk.......", "hh.....kk.....hh", ".hhhh..kk..hhhh.", ".....hhkkhh.....", "hhhhhhhkkhhhhhhh", ".....hhkkhh.....", ".hhhh..kk..hhhh.", "hh.....kk.....hh", ".......kk.......", ".......kk.......", "..cccccccccccc..", ".c............c.", "................", "................", "................"},   /* strider */
    {"................", "..aa........aa..", ".aaaa......aaaa.", ".aa.aa....aa.aa.", ".aa..a....a..aa.", "..a..........a..", "..aaaa....aaaa..", "...aaaaaaaaaa...", "..aaaaaaaaaaaa..", "..aeaaaaaaaaea..", "...aaaaaaaaaa...", "..aaaaaaaaaaaa..", "...aaaaaaaaaa...", "....aaaaaaaa....", ".....aaaaaa.....", "......aaaa......"},   /* crayfish */
    {"................", "................", "................", "................", "................", "................", "................", "...qqqq.........", "..qqqqqqq.......", ".qqeqqqqqq......", ".qqqqqq.qqq.....", "..qqq....qqq....", "..........qqq...", "...........qq...", "................", "................"},   /* worm */
    {"................", "h...............", ".h..............", "..h.............", "...hhh..........", "..hhehh.........", "..hhhhhhhh......", "...hhhhhhhhh....", "....hhhhhhhhh...", "...h.hhhhhhhhh..", "..h..h...h..hh..", ".h..h.....h..h..", "h..h.......h..h.", "................", "................", "................"},   /* cricket */
    {"................", "................", "................", "................", "................", "......pppp......", "....pwwwwwp.....", "..pwwwwwwwwwp.pp", ".pwwwwwwwwwwwppp", ".pqwwwwwwwwwwppp", "..pwwwwwwwwwp.pp", "...ppwwwwwp.....", ".....pppppp.....", "................", "................", "................"},   /* blind */
    {"................", "................", ".k............k.", "k.k..........k.k", "k..k.kkkkkk.k..k", ".k.kkkekkekkk.k.", "k.kkkkkkkkkkkk.k", "..kkkkkkkkkkkk..", "k.kkkkkkkkkkkk.k", ".k.kkkkkkkkkk.k.", "k..kkkkkkkkkk..k", "k...kkk..kkk...k", "k..............k", "................", "................", "................"},   /* spider */
    {"................", "................", "................", "................", "................", ".....cccc.......", "...cccccccc.....", "..cccwcccccc..c.", ".ccecwcccccc.ccc", ".cccccccccccccc.", "..cccccccccc.cc.", "...ccwwwwcc...c.", ".....cccc.......", "................", "................", "................"},   /* fish */
    {"................", "................", "................", "................", "................", "...lllll........", "..lllllll.......", ".llellllll......", ".lllllllllll....", ".lllllllllllll..", "..lllllll..lllll", "...lllll......ll", "................", "................", "................", "................"},   /* tadpole */
};   /* 16 x 16, a letter a colour (kit.c): drawn so each tells from the others small, and dark when not found */
_Static_assert(sizeof album / sizeof album[0] >= NLV, "the life entries");

bool life_known(int lv) { return album_has(nalbum - NLV + lv); }

/* A life at x, y, z: found when within reach of the eye, in front (60 degrees of the look) and with nothing opaque between. */
void life_seen(int lv, float x, float y, float z, float reach)
{
    if (life_known(lv) || !in_world) return;
    float dx = x - P.x, dy = y - (P.y + 1.6f), dz = z - P.z, h2 = dx * dx + dz * dz, d2 = h2 + dy * dy;
    if (d2 > reach * reach) return;
    float dot = dx * fcos(P.yaw) + dz * fsin(P.yaw);
    if (h2 > 1.0f && (dot <= 0 || dot * dot < 0.25f * h2)) return;
    int n = (int)(sqrtf(d2) * 2) + 1;
    for (int i = 1; i < n; i++) {                          /* half a block at a time, eye to it */
        float f = (float)i / (float)n;
        if (bflag[get(ffloor(P.x + dx * f), ffloor(P.y + 1.6f + dy * f), ffloor(P.z + dz * f))] & F_OPAQUE) return;
    }
    album_find(AL_LIFE, lv);
}

/* ---------- hats ---------- */

const char *const hat_name[NHAT] = {"NO HAT", "CAP", "FLOWER CROWN", "PARTY HAT", "BOW", "TOP HAT", "CROWN",
                                    "BUBBLE HELMET", "FROST CROWN", "GOLDEN CROWN", "BEANIE", "CHEF'S HAT", "PIRATE HAT",
                                    "SUN HAT", "VIKING HELMET", "LEAF", "WIZARD HAT", "HALO"};

/* Album finds a hat needs; 0: always there, or earned another way. */
int hat_need(int h)
{
    static const uint8_t need[NHAT] = {0, 0, 8, 0, 20, 35, 0};   /* (the rest: 0, earned in S.hats) */
    return need[h];
}

bool hat_unlocked(int h)
{
    if (h >= HAT_BUBBLE) return S.hats >> h & 1;           /* gifts, golden lights, photo requests */
    if (h == HAT_NONE) return true;
    if (h == HAT_PARTY || h == HAT_CROWN) {                /* a pet; the ending */
        for (int k = 0; k < nalbum; k++)
            if (album[k].kind == AL_PLACE && album[k].id == (h == HAT_PARTY ? PL_PET : PL_BEACON)) return album_has(k);
        return false;
    }
    return album_count() >= hat_need(h);
}

/* ---------- the album ---------- */

static uint32_t *album_word(int k) { return k >> 5 < ALBUM_WORDS ? &S.album[k >> 5] : &S.album_more[(k >> 5) - ALBUM_WORDS]; }
bool album_has(int k) { return (*album_word(k) >> (k & 31)) & 1; }
bool album_item(int id) { for (int k = 0; k < nalbum; k++) if (album[k].kind == AL_ITEM && album[k].id == id) return album_has(k); return false; }

/* Known by possession (Minecraft's recipe book, Valheim): a recipe shows once its result or one of its ingredients
 * is in the bag or has been found (the collection, shared by every world). The sun stone: the desert's gift. */
static bool item_seen(int id) { return inv_count(id) > 0 || album_item(id); }
bool recipe_known(int r)
{
    if (recipes[r].out == SUNSTONE) return has_gift(GF_SUN);
    if (M.mode == MODE_CREATIVE || item_seen(recipes[r].out)) return true;
    for (int k = 0; k < 3; k++) if (recipes[r].in[k][1] && item_seen(recipes[r].in[k][0])) return true;
    return false;
}

int album_count(void)
{
    int n = 0;
    for (int k = 0; k < nalbum; k++) n += album_has(k);
    return n;
}

const char *album_name(int k)
{
    if (album[k].kind == AL_ITEM) return items[album[k].id].name;
    if (album[k].kind == AL_MOB) return mob_name(album[k].id);
    if (album[k].kind == AL_LIFE) return life_name[album[k].id];
    return place_of(album[k].id);
}

/* What to do to find an entry, shown under a dark outline. */
const char *album_hint(int k)
{
    if (album[k].kind == AL_PLACE) return album[k].id == PL_GIFT ? "BY DAY, A LANTERN BRINGS ONE" : album[k].id >= PL_LAND0 ? "LIGHT ITS WONDER, COME BACK TOMORROW" :
                                          album[k].id >= PL_ISLAND ? wonder_hint[album[k].id - PL_ISLAND] : place_hint[album[k].id];
    if (album[k].kind == AL_LIFE) return life_hint[album[k].id];
    if (album[k].kind == AL_MOB) return album[k].id == MOB_OWL ? "LIGHT A GIANT TREE" : album[k].id == MOB_FOX ? "WATCH THE GRASS AT DUSK" : "GO NEAR ONE ON GRASS";
    int id = album[k].id;
    for (int r = 0; r < nrecipes; r++)
        if (recipes[r].out == id)
            return recipes[r].station == ST_FURNACE ? "MADE IN A FURNACE" :
                   recipes[r].station == ST_TABLE ? "MADE AT A CRAFTING TABLE" : "CRAFTED FROM YOUR INVENTORY";
    return "FOUND IN THE WORLD";
}

void album_find(int kind, int id)
{
    if (!in_world) return;
    int k = 0;
    while (k < nalbum && !(album[k].kind == kind && album[k].id == id)) k++;
    if (k == nalbum || album_has(k)) return;
    *album_word(k) |= 1u << (k & 31);                    /* kept and measured, not announced: the lists are muted */
    SES.finds++;
    trail(TK_FIND, k);
    settings_save();
}

void album_icon(uint16_t *fb, int x, int y, int k, bool found)
{
    const album_t *a = &album[k];
    if (a->kind == AL_ITEM) {
        if (found) kit_item(fb, x, y, a->id, KI_NORMAL);
        else kit_item(fb, x, y, a->id, KI_SHADOW);
    } else if (a->kind == AL_LIFE) {
        kit_pixmap16(fb, x, y, life_art[a->id], found ? KI_NORMAL : KI_SHADOW);
    } else if (a->kind == AL_MOB) {
        draw_creature(fb, x + (a->id == MOB_BOAR || a->id == MOB_FOX ? 2 : 4), y + 4,
                      1, a->id, NULL, HAT_NONE, !found);
    } else if (a->id == PL_PET) {
        draw_creature(fb, x + 2, y + 4, 1, MOB_BOAR, NULL, HAT_PARTY, !found);
    } else {
        if (found) kit_item(fb, x, y, place_icon_of(a->id), KI_NORMAL);
        else kit_item(fb, x, y, place_icon_of(a->id), KI_SHADOW);
    }
}

/* Places count when the player stands in them. */
void places_check(void)
{
    int x = ffloor(P.x), y = ffloor(P.y), z = ffloor(P.z), below = get(x, y - 1, z);
    if (y < 12) album_find(AL_PLACE, PL_DEEP);
    if (S.seasons != SEASONS_OFF && svc_today()) album_find(AL_PLACE, PL_SPRING + season_now());   /* a year of play: each season counts once */
    if (P.on_ground && below == SNOW) album_find(AL_PLACE, PL_PEAK);
    if (P.on_ground && below == SAND && desert_at(x, z)) album_find(AL_PLACE, PL_DESERT);
    if (get(x, y, z) == WATER && get(x, y - 3, z) == WATER && get(x, y - 5, z) == WATER) album_find(AL_PLACE, PL_SEA);
}

/* ---------- letter codes: 5 bits per letter, no 0/O or 1/I to mix up ---------- */

const char code_chars[33] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";

void code_text(uint32_t v, int nchar, char *out)
{
    for (int i = nchar - 1; i >= 0; i--) { out[i] = code_chars[v & 31]; v >>= 5; }
    out[nchar] = 0;
}

bool code_parse(const char *s, int nchar, uint32_t *v)
{
    uint32_t r = 0;
    for (int i = 0; i < nchar; i++) {
        int k = 0;
        while (k < 32 && code_chars[k] != s[i]) k++;
        if (k == 32) return false;
        r = r << 5 | (uint32_t)k;
    }
    *v = r;
    return true;
}

/* A race time comes with a code made from the day and the time, so a friend's
 * console can tell a real time from a made-up one (offline, like the checksum
 * in an old password). */
uint32_t race_code(uint32_t day, uint32_t secs)
{
    uint32_t h = day * 2654435761u ^ (secs + 0x51u) * 2246822519u ^ 0xC0DE5EEDu;
    h = (h ^ (h >> 15)) * 2246822519u;
    h = (h ^ (h >> 13)) * 3266489917u;
    return (h ^ (h >> 16)) & 0xFFFFFu;
}
