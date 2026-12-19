/*
 * words.c - names: the ideas offered before anything is typed, and the words
 * the letter entry completes (the rest of a word shows in grey: R takes it,
 * L shows another). Typing is the last resort on a pad, so most names are
 * picked from a list, and the rest take 2-3 letters and one press.
 *
 * Each list is in rank order: the names people give most come first, so
 * they complete first. All of it is constant (flash on the board, no RAM).
 * The lists are picked by hand: a completion can only be a whole word from
 * here, so nothing rude can ever be offered. build/names checks the lists.
 *
 * Prior art (see HISTORY.md): Pokemon's preset names, AAC word completion,
 * and letter prediction in scanning keyboards (Sibyletter, Huffman scanning):
 * an empty slot starts at the likeliest letter instead of A, but the letters
 * stay in A-Z order (moving letters around costs more than it saves).
 */
#include "lightkeep.h"

/* Given by the game to a new pet (at random) and offered when naming one. */
static const char *const pet_ideas[] = {
    "PIPPA", "TRUFFLE", "BISCUIT", "MOCHI", "PEANUT", "WAFFLE", "PICKLE", "NOODLE", "BEAN", "COCO",
    "TOFU", "MAPLE", "PEBBLE", "CLOVER", "BUTTONS", "SPROUT", "JUNIPER", "OLIVE", "FIG", "DUMPLING",
    "SUNNY", "ZIGGY", "POPPY", "BLOSSOM", "TWIG", "NUTMEG", "MUFFIN", "PUDDING", "SPROCKET", "BEANIE",
    "CRUMB", "FLUFF",
};

/* What pets are called (the most given first), then children's names: a pet often gets a friend's. */
static const char *const pets[] = {
    "MAX", "LUNA", "BELLA", "CHARLIE", "MILO", "DAISY", "LUCY", "COOPER", "TEDDY", "LEO",
    "BAILEY", "ROCKY", "BUDDY", "OLIVER", "LOLA", "BEAR", "MOLLY", "SADIE", "STELLA", "NALA",
    "SIMBA", "OREO", "ROSIE", "RUBY", "PENNY", "WINSTON", "TUCKER", "DUKE", "ZOE", "GINGER",
    "SHADOW", "SMOKEY", "TIGER", "KITTY", "MITTENS", "FELIX", "OSCAR", "JACK", "TOBY", "BUSTER",
    "BRUNO", "ROXY", "PEPPER", "HONEY", "BUTTER", "CARAMEL", "COOKIE", "CUPCAKE", "SUGAR", "CANDY",
    "FLUFFY", "SNOWY", "SNOWBALL", "PATCH", "SPOT", "SPARKY", "LUCKY", "HAPPY", "SMILEY", "BUBBLES",
    "THUMPER", "HOPPY", "BUNNY", "CARROT", "BUGS", "PIGGY", "HAMMY", "OINKY", "PORKY", "BACON",
    "ACORN", "HAZEL", "WILLOW", "IVY", "BRAMBLE", "BERRY", "CHERRY", "PEACH", "MANGO", "KIWI",
    "LEMON", "MINT", "PICKLES", "NUGGET", "TATER", "BEANS", "JELLY", "TOFFEE", "FUDGE", "MARSHA",
    "ZIGZAG", "ROCKET", "COMET", "STAR", "MOON", "SKY", "STORM", "THUNDER", "BLAZE", "ZEUS",
    "APOLLO", "ATLAS", "DIESEL", "RANGER", "SCOUT", "HUNTER", "GIZMO", "BANDIT", "RASCAL", "SNICKERS",
    "PRINCESS", "PRINCE", "KING", "QUEEN", "DUCHESS", "BARON", "CAPTAIN", "CHIEF", "BOSS", "HERO",
    "EMMA", "OLIVIA", "AVA", "MIA", "SOPHIA", "AMELIA", "ISABELLA", "HARPER", "ELLA", "GRACE",
    "CHLOE", "LILY", "HANNAH", "NORA", "RILEY", "EMILY", "SOFIA", "LAYLA", "ALICE", "EVA",
    "LIAM", "NOAH", "JAMES", "LUCAS", "HENRY", "ETHAN", "MASON", "LOGAN", "JACOB", "DANIEL",
    "SAM", "ALEX", "ADAM", "BEN", "TOM", "FINN", "ARLO", "THEO", "OWEN", "LEON",
    "MATEO", "SANTI", "TOMAS", "VALENTIN", "BAUTISTA", "FRANCO", "JUAN", "PEDRO", "DIEGO", "NICO",
    "MARTINA", "CATALINA", "LUCIA", "VALEN", "JUANA", "PAULA", "CAMILA", "AMBAR", "ABRIL", "MORA",
};

/* Spots worth coming back to (the picker's ones too: typing them completes). */
static const char *const places[] = {
    "HOME", "HOUSE", "BASE", "CAVE", "MINE", "FARM", "LAKE", "BEACH", "FOREST", "HILLTOP",
    "MY SPOT", "DIAMONDS", "TREASURE", "TOWER", "BRIDGE", "VIEW", "CASTLE", "VILLAGE", "CAMP", "CAMPFIRE",
    "GARDEN", "ORCHARD", "MEADOW", "FIELD", "VALLEY", "CLIFF", "CANYON", "MOUNTAIN", "PEAK", "SUMMIT",
    "RIVER", "OCEAN", "POND", "ISLAND", "DESERT", "JUNGLE", "SWAMP", "SNOW", "ICE", "VOLCANO",
    "IRON", "GOLD", "COAL", "GEMS", "CRYSTAL", "LAVA", "QUARRY", "TUNNEL", "PIT", "DUNGEON",
    "TEMPLE", "FORTRESS", "BEACON", "PORTAL", "SECRET", "HIDEOUT", "LOOKOUT", "DOCK", "HARBOR", "BOAT",
    "BARN", "STABLE", "PEN", "ZOO", "PETS", "BUNNIES", "BOARS", "FLOWERS", "WHEAT", "TREES",
    "SHOP", "MARKET", "TOWN", "CITY", "SCHOOL", "PARK", "ARENA", "MAZE", "TRAP", "WELL",
};

/* What worlds are called. */
static const char *const worlds[] = {
    "MY WORLD", "WONDER", "DREAMS", "MAGIC", "DRAGON", "PIXEL", "BLOCKY", "BLOCKS", "QUEST", "EPIC",
    "KINGDOM", "EMPIRE", "PLANET", "GALAXY", "COSMOS", "SPACE", "PARADISE", "RAINBOW", "STARLAND", "SKYLAND",
    "MOONBASE", "FUNLAND", "TOYLAND", "SWEETS", "FROSTY", "SUMMER", "WINTER", "AUTUMN", "SPRING", "SUNSHINE",
    "EARTH", "TERRA", "NOVA", "ALPHA", "OMEGA", "LEGEND", "HEROES", "TITAN", "MYSTERY", "SPOOKY",
    "WILD", "SAFARI", "PIRATES", "KNIGHTS", "WIZARDS", "FAIRY", "UNICORN", "PHOENIX", "AURORA", "ATLANTIS",
    "OASIS", "HAVEN", "EDEN", "ZEN", "CHILL", "COZY", "TINY", "GIANT", "SUPER", "MEGA",
};

static const struct { const char *const *w; int n; } lists[NWL] = {
    {pet_ideas, sizeof pet_ideas / sizeof *pet_ideas}, {pets, sizeof pets / sizeof *pets},
    {places, sizeof places / sizeof *places}, {worlds, sizeof worlds / sizeof *worlds},
};

int words_n(int list) { return list >= 0 && list < NWL ? lists[list].n : 0; }
const char *words_at(int list, int i) { return words_n(list) ? lists[list].w[(unsigned)i % (unsigned)lists[list].n] : ""; }

/* The lists a name completes from, best first. */
static const int8_t chain_pet[] = {WL_PETS, WL_PET_IDEAS, -1}, chain_mark[] = {WL_PLACES, -1},
                    chain_world[] = {WL_WORLDS, WL_PLACES, WL_PET_IDEAS, WL_PETS, -1},
                    chain_plan[] = {WL_PLACES, WL_WORLDS, -1};

static const int8_t *chain_of(int kind)
{
    return kind == E_PET_NAME ? chain_pet : kind == E_MARK_NAME ? chain_mark : kind == E_WORLD_NAME ? chain_world :
           kind == E_PLAN_NAME ? chain_plan : 0;
}

static bool same(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return *a == *b; }

static bool listed_before(const int8_t *ch, int c, const char *w)   /* in an earlier list of the chain */
{
    for (int k = 0; k < c; k++)
        for (int i = 0; i < lists[ch[k]].n; i++) if (same(lists[ch[k]].w[i], w)) return true;
    return false;
}

/* The words longer than pre[0..n) that start with it, best first: the alt-th goes to out (if given),
   *rank (if given) gets where want is (-1: not there). Returns how many there are. */
static int walk(int kind, const char *pre, int n, int alt, char *out, const char *want, int *rank)
{
    const int8_t *ch = chain_of(kind);
    int found = 0;
    if (out) out[0] = 0;
    if (rank) *rank = -1;
    if (ch && n > 0)
        for (int c = 0; ch[c] >= 0; c++)
            for (int i = 0; i < lists[ch[c]].n; i++) {
                const char *w = lists[ch[c]].w[i];
                int k = 0;
                while (k < n && w[k] == pre[k]) k++;
                if (k < n || !w[n] || listed_before(ch, c, w)) continue;
                if (out && found == alt) { for (k = 0; w[k]; k++) out[k] = w[k]; out[k] = 0; }
                if (rank && want && same(w, want)) *rank = found;
                found++;
            }
    return found;
}

int words_complete(int kind, const char *pre, int n, int alt, char *out, int *count)
{
    int found = walk(kind, pre, n, alt, out, 0, 0), len = 0;
    while (out[len]) len++;
    if (count) *count = found;
    return len;
}

int words_rank(int kind, const char *pre, int n, const char *w)
{
    int at;
    walk(kind, pre, n, 0, 0, w, &at);
    return at;
}

/* The likeliest letter after each letter (index 0: the first letter), counted over
   every list above: an empty slot starts there. build/names recounts it from the lists. */
static const char next_letter[28] = "SRAAIRFEANUEEADNEUATENAIYLE";

char words_next(char prev)
{
    if (prev >= 'A' && prev <= 'Z') return next_letter[prev - 'A' + 1];
    return next_letter[0];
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
