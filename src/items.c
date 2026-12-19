/*
 * items.c - what things are: item names and kinds, how long a block takes to
 * break with which tool and what it drops, the recipes, the inventory, and
 * chest loot.
 */
#include "lightkeep.h"

#define BLK(n) {n, K_BLOCK, 0, 0}
const item_t items[NITEM] = {
    [AIR] = {"", K_NONE, 0, 0}, [GRASS] = BLK("GRASS"), [DIRT] = BLK("DIRT"), [STONE] = BLK("STONE"),
    [COBBLE] = BLK("COBBLESTONE"), [PLANKS] = BLK("PLANKS"), [LOG] = BLK("LOG"),
    [LOG_X] = BLK("LOG"), [LOG_Z] = BLK("LOG"),
    [LEAVES] = BLK("LEAVES"), [SAND] = BLK("SAND"), [WATER] = {"WATER", K_NONE, 0, 0},
    [SNOW] = BLK("SNOW"), [GRAVEL] = BLK("GRAVEL"), [BEDROCK] = BLK("BEDROCK"),
    [COAL_ORE] = BLK("COAL ORE"), [IRON_ORE] = BLK("IRON ORE"), [GEM_ORE] = BLK("GEM ORE"),
    [TABLE] = BLK("CRAFTING TABLE"), [FURNACE] = BLK("FURNACE"), [TORCH] = BLK("TORCH"),
    [CHEST] = BLK("CHEST"), [CHEST_OPEN] = BLK("CHEST"), [MOSSY] = BLK("MOSSY STONE"),
    [FARMLAND] = BLK("FARMLAND"), [CROP0] = {"WHEAT", K_NONE, 0, 0}, [CROP1] = {"WHEAT", K_NONE, 0, 0},
    [CROP2] = {"WHEAT", K_NONE, 0, 0}, [SAPLING] = BLK("SAPLING"), [STONEBRICK] = BLK("STONE BRICKS"),
    [BEACON] = BLK("BEACON"), [GLASS] = BLK("GLASS"), [LAMP] = BLK("LAMP"),
    [FLOWER_R] = BLK("RED FLOWER"), [FLOWER_Y] = BLK("YELLOW FLOWER"), [FLOWER_B] = BLK("BLUE FLOWER"),
    [FLOWER_W] = BLK("WHITE FLOWER"), [BLOOM] = BLK("BIG FLOWER"), [BRICKS] = BLK("BRICKS"),
    [PAINT0] = BLK("WHITE BLOCK"), BLK("RED BLOCK"), BLK("ORANGE BLOCK"), BLK("YELLOW BLOCK"),
    BLK("GREEN BLOCK"), BLK("CYAN BLOCK"), BLK("BLUE BLOCK"), BLK("PURPLE BLOCK"), BLK("PINK BLOCK"),
    BLK("BROWN BLOCK"), BLK("GREY BLOCK"), BLK("IRON GATE"), [DOOR] = BLK("DOOR"), [BED] = BLK("BED"), [BED_NX] = BLK("BED"), [BED_Z] = BLK("BED"), [BED_NZ] = BLK("BED"),
    [LIGHT] = BLK("OLD LIGHT"), [GOLDLIGHT] = BLK("GOLDEN LIGHT"), [LIT] = BLK("LIT LIGHT"), [CRYSTAL] = BLK("CRYSTAL"),
    [SANDSTONE] = BLK("SANDSTONE"), [ICE] = BLK("ICE"), [SUNSTONE] = BLK("SUN STONE"),
    [I_STICK] = {"STICK", K_MAT, 0, 0}, [I_COAL] = {"COAL", K_MAT, 0, 0},
    [I_IRON] = {"IRON BAR", K_MAT, 0, 0}, [I_GEM] = {"SKY GEM", K_MAT, 0, 0},
    [I_RAW_MEAT] = {"RAW MEAT", K_FOOD, 0, 3}, [I_COOKED_MEAT] = {"COOKED MEAT", K_FOOD, 0, 8},
    [I_APPLE] = {"APPLE", K_FOOD, 0, 4}, [I_MUSHROOM] = {"MUSHROOM", K_FOOD, 0, 2}, [I_SEEDS] = {"SEEDS", K_MAT, 0, 0},
    [I_WHEAT] = {"WHEAT", K_MAT, 0, 0}, [I_BREAD] = {"BREAD", K_FOOD, 0, 6},
    [I_PICK1] = {"WOOD PICKAXE", K_PICK, 1, 0}, [I_PICK2] = {"STONE PICKAXE", K_PICK, 2, 0},
    [I_PICK3] = {"IRON PICKAXE", K_PICK, 3, 0}, [I_AXE1] = {"WOOD AXE", K_AXE, 1, 0},
    [I_AXE2] = {"STONE AXE", K_AXE, 2, 0}, [I_AXE3] = {"IRON AXE", K_AXE, 3, 0},
    [I_SHOVEL1] = {"WOOD SHOVEL", K_SHOVEL, 1, 0}, [I_SHOVEL2] = {"STONE SHOVEL", K_SHOVEL, 2, 0},
    [I_SHOVEL3] = {"IRON SHOVEL", K_SHOVEL, 3, 0}, [I_SWORD1] = {"WOOD SWORD", K_SWORD, 1, 0},
    [I_SWORD2] = {"STONE SWORD", K_SWORD, 2, 0}, [I_SWORD3] = {"IRON SWORD", K_SWORD, 3, 0},
    [I_HOE] = {"HOE", K_HOE, 1, 0}, [I_BUCKET] = {"BUCKET", K_MAT, 0, 0},
    [I_WATER_BUCKET] = {"WATER BUCKET", K_MAT, 0, 0},
    [I_ROD] = {"FISHING ROD", K_ROD, 1, 0}, [I_RAW_FISH] = {"RAW FISH", K_FOOD, 0, 2}, [I_COOKED_FISH] = {"COOKED FISH", K_FOOD, 0, 6},
    [I_WORM] = {"WORM", K_MAT, 0, 0},
    [I_FROG] = {"FROG", K_MAT, 0, 0},
    [I_CRAYFISH] = {"CRAYFISH", K_FOOD, 0, 3},   /* (LIFE.md 8: eaten raw, or on the hook) */
};

/* Frames to break by hand (0 = never), the tool that speeds it up, the
 * pickaxe tier needed for a drop, and the drop. */
typedef struct { uint8_t hard, tool, need, drop; } binfo_t;
static const binfo_t binfo[NBLOCK] = {
    [GRASS] = {18, K_SHOVEL, 0, DIRT}, [DIRT] = {15, K_SHOVEL, 0, DIRT}, [STONE] = {45, K_PICK, 1, COBBLE},
    [COBBLE] = {60, K_PICK, 1, COBBLE}, [PLANKS] = {60, K_AXE, 0, PLANKS}, [LOG] = {60, K_AXE, 0, LOG},
    [LEAVES] = {6, K_NONE, 0, AIR}, [SAND] = {15, K_SHOVEL, 0, SAND}, [SNOW] = {6, K_SHOVEL, 0, SNOW},
    [GRAVEL] = {18, K_SHOVEL, 0, GRAVEL}, [COAL_ORE] = {90, K_PICK, 1, I_COAL},
    [IRON_ORE] = {90, K_PICK, 2, IRON_ORE}, [GEM_ORE] = {90, K_PICK, 3, I_GEM},
    [TABLE] = {75, K_AXE, 0, TABLE}, [FURNACE] = {105, K_PICK, 1, FURNACE}, [TORCH] = {1, K_NONE, 0, TORCH},
    [CHEST] = {75, K_AXE, 0, PLANKS}, [CHEST_OPEN] = {75, K_AXE, 0, PLANKS}, [MOSSY] = {60, K_PICK, 1, MOSSY},
    [FARMLAND] = {15, K_SHOVEL, 0, DIRT}, [CROP0] = {1, K_NONE, 0, I_SEEDS}, [CROP1] = {1, K_NONE, 0, I_SEEDS},
    [CROP2] = {1, K_NONE, 0, I_WHEAT}, [SAPLING] = {1, K_NONE, 0, SAPLING},
    [STONEBRICK] = {45, K_PICK, 1, STONEBRICK}, [BEACON] = {90, K_PICK, 1, BEACON},
    [GLASS] = {12, K_NONE, 0, GLASS}, [LAMP] = {20, K_NONE, 0, LAMP}, [BRICKS] = {45, K_PICK, 1, BRICKS},
    [FLOWER_R] = {1, K_NONE, 0, FLOWER_R}, [FLOWER_Y] = {1, K_NONE, 0, FLOWER_Y},
    [FLOWER_B] = {1, K_NONE, 0, FLOWER_B}, [FLOWER_W] = {1, K_NONE, 0, FLOWER_W}, [BLOOM] = {1, K_NONE, 0, BLOOM},
#define PB(i) [PAINT0 + i] = {40, K_AXE, 0, PAINT0 + i}
    PB(0), PB(1), PB(2), PB(3), PB(4), PB(5), PB(6), PB(7), PB(8), PB(9), PB(10),
#undef PB
    [GATE] = {90, K_PICK, 1, GATE},
    [DOOR] = {60, K_AXE, 0, DOOR},          /* one door, whichever half is broken */
    [LOG_X] = {60, K_AXE, 0, LOG}, [LOG_Z] = {60, K_AXE, 0, LOG},   /* a fallen log drops a log */
    [BED] = {30, K_AXE, 0, BED}, [BED_NX] = {30, K_AXE, 0, BED}, [BED_Z] = {30, K_AXE, 0, BED}, [BED_NZ] = {30, K_AXE, 0, BED},   /* any way round drops a bed */
    [CRYSTAL] = {40, K_PICK, 1, CRYSTAL}, [SANDSTONE] = {45, K_PICK, 1, SANDSTONE}, [ICE] = {25, K_PICK, 0, ICE},
    [SUNSTONE] = {30, K_PICK, 0, SUNSTONE},   /* (the old lights never break: hard 0) */
};

int block_tool(int b) { return binfo[b].tool; }

int break_frames(int b, int held, bool *drops)
{
    const binfo_t *bi = &binfo[b];
    if (!bi->hard) { *drops = false; return 0; }
    const item_t *it = &items[held];
    int tier = it->kind >= K_PICK ? it->tier : 0;
    int speed = bi->tool != K_NONE && it->kind == bi->tool ? 2 * tier : 1;
    if (speed < 1) speed = 1;
    *drops = bi->need == 0 || (it->kind == K_PICK && tier >= bi->need);
    int f = *drops ? bi->hard / speed : bi->hard * 10 / 3;   /* wrong tool: slow, nothing drops */
    return f < 1 ? 1 : f;
}

/* The item a broken block gives (AIR = nothing); r is a random number. */
int block_drop(int b, uint32_t r, int *n)
{
    *n = 1;
    if (b == LEAVES) {                                     /* an apple in 20 (autumn: in 5), times wild_food_k */
        if (r % 12 == 0) return SAPLING;
        uint32_t u = (r >> 8) & 0xFFFF, den = season_now() == AUTUMN ? 5 : 20;
        return u * den * 256 < 65536u * (uint32_t)wild_food_k(food_stock()) ? I_APPLE : AIR;
    }
    if (b == GRASS && r % 6 == 0) return I_SEEDS;           /* sometimes seeds instead of dirt */
    return binfo[b].drop;
}

/* A ripe apple is a property of its leaf, not a roll at the break, so it can be drawn and found (render.c, the
 * food signs): a leaf holds one when its hash for this season is under the cut, the cut the blind roll's own odds
 * (block_drop: an apple in 20, autumn 5, times wild_food_k, of the 11 in 12 that are no sapling) at the stock as it
 * was at the last hour. A hungry world shows more apples, a fed one fewer; the snapshot keeps them from coming and
 * going as you eat. */
static uint16_t apple_cut;
static uint8_t apple_salt;                  /* the season's: a new crop each season */
static uint32_t apple_hr = ~0u;
void apple_set(uint32_t hour)
{
    if (hour == apple_hr) return;
    apple_hr = hour;
    apple_salt = (uint8_t)season_now();
    uint32_t den = season_now() == AUTUMN ? 5 : 20, c = 256u * 11 * (uint32_t)wild_food_k(food_stock()) / (den * 12);
    apple_cut = (uint16_t)(c > 65535 ? 65535 : c);
}
bool leaf_apple(int x, int y, int z)
{
    return (hash4(x, y, z, 97 + apple_salt) & 0xFFFF) < apple_cut;
}
uint32_t apple_sig(void) { return apple_cut | (uint32_t)apple_salt << 16; }
size_t food_ram(void) { return sizeof apple_cut + sizeof apple_salt + sizeof apple_hr; }

/* Food on hand, in points: the stomach and every food carried (raw meat at what it gives raw). */
int food_stock(void)
{
    int f = P.food;
    for (int id = 1; id < NITEM; id++) if (items[id].kind == K_FOOD) f += inv_count(id) * items[id].food;
    return f;
}

/* Wild food's odds (apples from leaves, a boar's meat), in 256ths: 2^((30 - stock) / 6), from 4x down to 1/16x.
 * Hunger takes 2 points a minute in play, about 30 a day: the stock settles where supply x k = demand, at
 * 30 + 6 log2(supply / demand), so foraging twice as hard buys 6 points more, not twice the food; from half the
 * demand to 4x it, the stock stays in 10 .. 45, 8x at 48 (build/food). Farms are left alone: a farm is a plan, its yield sure. */
int wild_food_k(int stock)
{
    static const uint16_t frac[FOOD_HALF] = {256, 287, 323, 362, 406, 456};   /* 256 x 2^(i/6) */
    int e = FOOD_TARGET - stock;
    if (e >= 2 * FOOD_HALF) return 1024;
    if (e <= -4 * FOOD_HALF) return 16;
    int w = e >= 0 ? e / FOOD_HALF : -((-e + FOOD_HALF - 1) / FOOD_HALF), i = e - w * FOOD_HALF;
    return w >= 0 ? frac[i] << w : frac[i] >> -w;
}

/* A boar's meat: 1 to 3, times wild_food_k (rounded at random by r's high bits; 0 when the stock is high). */
int wild_meat(uint32_t r)
{
    int n = 1 + (int)(r % 3);
    return (n * wild_food_k(food_stock()) + (int)((r >> 8) & 255)) >> 8;
}

int tool_max(int id)
{
    int t = items[id].tier;
    return items[id].kind < K_PICK ? 0 : t == 1 ? 60 : t == 2 ? 132 : 250;
}

/* A hit's damage at full charge and the frames to charge it (Minecraft's attack speed: a swing too soon
   does less, damage x (0.2 + 0.8 c^2)). Each sword tier saves a hit on a 20-hp beast (hand 20, wood 4,
   stone 3, iron 2): every upgrade is felt. An axe hits harder and slower: fewer swings, each a longer wait. */
int weapon_damage(int held)
{
    const item_t *it = &items[held];
    static const uint8_t sword[4] = {1, 5, 7, 10}, axe[4] = {1, 7, 10, 14};
    if (it->kind == K_SWORD) return sword[it->tier & 3];
    if (it->kind == K_AXE) return axe[it->tier & 3];
    if (it->kind == K_PICK) return 1 + it->tier;
    return 1;
}

int weapon_charge(int held)
{
    int k = items[held].kind;
    return k == K_SWORD ? 18 : k == K_AXE ? 30 : k >= K_PICK ? 24 : 8;   /* 0.6 s, 1 s, 0.8 s, a fist 0.27 s */
}

int hit_damage(int held, int since)
{
    int need = weapon_charge(held), d = weapon_damage(held);
    if (since >= need) return d;
    float c = (float)since / (float)need;
    int r = (int)((float)d * (0.2f + 0.8f * c * c) + 0.5f);
    return r < 1 ? 1 : r;
}

/* ---------- recipes ---------- */

const recipe_t recipes[] = {
    {PLANKS, 4, ST_HAND, {{LOG, 1}}},
    {I_STICK, 4, ST_HAND, {{PLANKS, 2}}},
    {TABLE, 1, ST_HAND, {{PLANKS, 4}}},
    {TORCH, 4, ST_HAND, {{I_COAL, 1}, {I_STICK, 1}}},
    {I_PICK1, 1, ST_TABLE, {{PLANKS, 3}, {I_STICK, 2}}},
    {I_AXE1, 1, ST_TABLE, {{PLANKS, 3}, {I_STICK, 2}}},
    {I_SHOVEL1, 1, ST_TABLE, {{PLANKS, 1}, {I_STICK, 2}}},
    {I_SWORD1, 1, ST_TABLE, {{PLANKS, 2}, {I_STICK, 1}}},
    {I_HOE, 1, ST_TABLE, {{PLANKS, 2}, {I_STICK, 2}}},
    {I_ROD, 1, ST_TABLE, {{I_STICK, 3}, {SAPLING, 1}}},   /* the line a sapling's bark twisted to cord, the hook a whittled stick's */
    {FURNACE, 1, ST_TABLE, {{COBBLE, 8}}},
    {I_PICK2, 1, ST_TABLE, {{COBBLE, 3}, {I_STICK, 2}}},
    {I_AXE2, 1, ST_TABLE, {{COBBLE, 3}, {I_STICK, 2}}},
    {I_SHOVEL2, 1, ST_TABLE, {{COBBLE, 1}, {I_STICK, 2}}},
    {I_SWORD2, 1, ST_TABLE, {{COBBLE, 2}, {I_STICK, 1}}},
    {I_PICK3, 1, ST_TABLE, {{I_IRON, 3}, {I_STICK, 2}}},
    {I_AXE3, 1, ST_TABLE, {{I_IRON, 3}, {I_STICK, 2}}},
    {I_SHOVEL3, 1, ST_TABLE, {{I_IRON, 1}, {I_STICK, 2}}},
    {I_SWORD3, 1, ST_TABLE, {{I_IRON, 2}, {I_STICK, 1}}},
    {I_BUCKET, 1, ST_TABLE, {{I_IRON, 3}}},
    {I_BREAD, 1, ST_TABLE, {{I_WHEAT, 3}}},
    {STONEBRICK, 4, ST_TABLE, {{STONE, 4}}},
    {BEACON, 1, ST_TABLE, {{I_GEM, 3}, {I_IRON, 5}, {TORCH, 1}}},
    {LAMP, 1, ST_TABLE, {{GLASS, 1}, {TORCH, 1}}},
    {DOOR, 1, ST_TABLE, {{PLANKS, 2}}},
    {BED, 1, ST_TABLE, {{PLANKS, 5}}},
    {SANDSTONE, 4, ST_TABLE, {{SAND, 4}}},
    {SUNSTONE, 1, ST_TABLE, {{SANDSTONE, 4}, {LAMP, 1}}},     /* known once a desert temple's light is lit (recipe_known) */
    /* painted blocks: planks and flowers; two flowers mix a colour */
    {PAINT0 + 0, 4, ST_TABLE, {{PLANKS, 4}, {FLOWER_W, 1}}},
    {PAINT0 + 1, 4, ST_TABLE, {{PLANKS, 4}, {FLOWER_R, 1}}},
    {PAINT0 + 2, 4, ST_TABLE, {{PLANKS, 4}, {FLOWER_R, 1}, {FLOWER_Y, 1}}},
    {PAINT0 + 3, 4, ST_TABLE, {{PLANKS, 4}, {FLOWER_Y, 1}}},
    {PAINT0 + 4, 4, ST_TABLE, {{PLANKS, 4}, {FLOWER_Y, 1}, {FLOWER_B, 1}}},
    {PAINT0 + 5, 4, ST_TABLE, {{PLANKS, 4}, {FLOWER_B, 1}, {FLOWER_W, 1}}},
    {PAINT0 + 6, 4, ST_TABLE, {{PLANKS, 4}, {FLOWER_B, 1}}},
    {PAINT0 + 7, 4, ST_TABLE, {{PLANKS, 4}, {FLOWER_R, 1}, {FLOWER_B, 1}}},
    {PAINT0 + 8, 4, ST_TABLE, {{PLANKS, 4}, {FLOWER_R, 1}, {FLOWER_W, 1}}},
    {PAINT0 + 9, 4, ST_TABLE, {{PLANKS, 4}, {DIRT, 1}}},
    {PAINT0 + 10, 4, ST_TABLE, {{PLANKS, 4}, {FLOWER_W, 1}, {I_COAL, 1}}},
    {GATE, 1, ST_TABLE, {{I_IRON, 6}}},   /* about 3 minutes of tunnelling (build/mine) */
    {I_IRON, 1, ST_FURNACE, {{IRON_ORE, 1}, {I_COAL, 1}}},
    {GLASS, 4, ST_FURNACE, {{SAND, 4}, {I_COAL, 1}}},
    {BRICKS, 4, ST_FURNACE, {{DIRT, 4}, {I_COAL, 1}}},
    {I_COOKED_MEAT, 1, ST_FURNACE, {{I_RAW_MEAT, 1}, {PLANKS, 1}}},
    {I_COOKED_FISH, 1, ST_FURNACE, {{I_RAW_FISH, 1}, {PLANKS, 1}}},
    {STONE, 4, ST_FURNACE, {{COBBLE, 4}, {I_COAL, 1}}},
};
const int nrecipes = (int)(sizeof recipes / sizeof recipes[0]);

/* ---------- inventory ---------- */

static bool stacks(int id) { return items[id].kind < K_PICK; }

static uint8_t hb_last[9];                 /* what each hotbar slot held last: it comes back there */

/* Things only crafted with go to the bag first; what is held and used, to the hotbar. */
static bool bag_first(int id)
{
    return (items[id].kind == K_MAT && id != I_SEEDS && id != I_BUCKET && id != I_WATER_BUCKET) || id == IRON_ORE;
}

static int fill_empty(int i, int id, int n)
{
    slot_t *s = &P.inv[i];
    if (s->n || !n) return n;
    int k = stacks(id) ? (n < 64 ? n : 64) : 1;
    s->id = (uint8_t)id; s->n = (uint8_t)k; s->dur = (uint16_t)tool_max(id);
    slot_gained(i);
    return n - k;
}

/* ---------- what has been found (the recipe book) ----------
 * The profile (slot 0) keeps one bit for each item the player has ever held, shared by every world. The bits sit where the old
 * collection put them (its places, creatures and lives are gone, their bits unused), so an old profile keeps its finds. */
#define NO 0xFFFF
static const uint16_t found_id[] = {
    LOG, PLANKS, I_STICK, TABLE, SAPLING, I_APPLE, DIRT, I_SEEDS, FLOWER_R, FLOWER_Y, FLOWER_B, FLOWER_W,
    I_PICK1, I_AXE1, I_SHOVEL1, I_SWORD1, I_HOE, COBBLE, I_COAL, TORCH, I_PICK2, I_AXE2, I_SHOVEL2, I_SWORD2,
    FURNACE, STONE, SAND, GLASS, LAMP, GRAVEL, SNOW, I_RAW_MEAT, I_COOKED_MEAT, I_WHEAT, I_BREAD, IRON_ORE,
    I_IRON, I_PICK3, I_AXE3, I_SHOVEL3, I_SWORD3, STONEBRICK, BRICKS, MOSSY, I_GEM, BEACON, PAINT0, PAINT0 + 1,
    PAINT0 + 2, PAINT0 + 3, PAINT0 + 4, PAINT0 + 5, PAINT0 + 6, PAINT0 + 7, PAINT0 + 8, PAINT0 + 9, PAINT0 + 10,
    PAINT0 + 11, NO, NO, NO, NO, NO, NO, NO, NO, NO, DOOR, BED, NO, NO, NO, NO, NO, NO, NO, CRYSTAL, SANDSTONE,
    ICE, SUNSTONE, NO, NO, NO, NO, NO, NO, NO, NO, NO, NO, NO, NO, NO, NO, NO, NO, NO, NO, NO, NO, NO, NO, NO,
    NO, NO, NO, NO, NO, NO, NO,
};
_Static_assert(sizeof found_id / sizeof found_id[0] <= (ALBUM_WORDS + ALBUM_MORE) * 32, "found bits");
static uint32_t *found_word(int k) { return k >> 5 < ALBUM_WORDS ? &S.album[k >> 5] : &S.album_more[(k >> 5) - ALBUM_WORDS]; }
static int found_bit(int id) { for (int k = 0; k < (int)(sizeof found_id / sizeof found_id[0]); k++) if (found_id[k] == id) return k; return -1; }
bool item_found(int id) { int k = found_bit(id); return k >= 0 && (*found_word(k) >> (k & 31) & 1); }
static void item_find(int id)
{
    int k = found_bit(id);
    if (k < 0 || !in_world || (*found_word(k) >> (k & 31) & 1)) return;
    *found_word(k) |= 1u << (k & 31);
    settings_save();
}

/* Known by possession (Minecraft's recipe book, Valheim): a recipe shows once its result or one of its ingredients
 * is in the bag or has been found. The sun stone: the desert's gift. */
static bool item_seen(int id) { return inv_count(id) > 0 || item_found(id); }
bool recipe_known(int r)
{
    if (recipes[r].out == SUNSTONE) return has_gift(GF_SUN);
    if (CREATIVE() || item_seen(recipes[r].out)) return true;
    for (int k = 0; k < 3; k++) if (recipes[r].in[k][1] && item_seen(recipes[r].in[k][0])) return true;
    return false;
}

/* Onto stacks of the same, then the hotbar slot that held it last, then empty
   slots: the bag first for materials, the hotbar first for the rest. */
int inv_add(int id, int n)
{
    if (n) item_find(id);
    int n0 = n;
    for (int i = 0; i < INV_N && n && stacks(id); i++) {
        slot_t *s = &P.inv[i];
        if (s->id == id && s->n < 64) {
            int k = 64 - s->n < n ? 64 - s->n : n;
            s->n = (uint8_t)(s->n + k); n -= k;
            slot_gained(i);
        }
    }
    for (int i = 0; i < 9 && n; i++) if (hb_last[i] == id) n = fill_empty(i, id, n);
    int first = bag_first(id) ? 9 : 0;
    for (int k = 0; k < INV_N && n; k++) n = fill_empty((first + k) % INV_N, id, n);
    tally_got(id, n0, n);
    if (n) trail(TK_LOST, id);
    return n;
}

/* How many more of id fit. */
int inv_room(int id)
{
    int n = 0;
    for (int i = 0; i < INV_N; i++) {
        const slot_t *s = &P.inv[i];
        if (!s->n) n += stacks(id) ? 64 : 1;
        else if (s->id == id && stacks(id)) n += 64 - s->n;
    }
    return n;
}

/* Every play frame: remember what the hotbar holds; a slot used up (the last
   block placed, a tool broken) takes the same thing from the bag. */
void hotbar_tick(void)
{
    for (int i = 0; i < 9; i++) {
        slot_t *s = &P.inv[i];
        if (s->n) { hb_last[i] = s->id; continue; }
        if (!hb_last[i]) continue;
        for (int j = 9; j < INV_N; j++)
            if (P.inv[j].n && P.inv[j].id == hb_last[i]) { *s = P.inv[j]; P.inv[j] = (slot_t){0, 0, 0}; slot_gained(i); break; }
    }
}

/* The player emptied hotbar slot i by hand: leave it empty. */
void hotbar_forget(int i) { if (i >= 0 && i < 9) hb_last[i] = 0; }

/* The order the bag is sorted in: tools (by kind, best first), blocks, materials, food; empty last. */
static int sort_group(int id)
{
    int k = items[id].kind;
    return k >= K_PICK ? 0 : k == K_BLOCK ? 1 : k == K_MAT ? 2 : 3;
}

static bool sorts_before(const slot_t *a, const slot_t *b)
{
    if (!a->n || !b->n) return a->n && !b->n;
    const item_t *ia = &items[a->id], *ib = &items[b->id];
    if (sort_group(a->id) != sort_group(b->id)) return sort_group(a->id) < sort_group(b->id);
    if (ia->kind >= K_PICK && ia->kind != ib->kind) return ia->kind < ib->kind;
    if (ia->kind >= K_PICK && ia->tier != ib->tier) return ia->tier > ib->tier;
    if (a->id != b->id) return a->id < b->id;
    return a->n != b->n ? a->n > b->n : a->dur > b->dur;
}

/* The bag (not the hotbar): stacks of the same merged, then in order, the empty slots last. */
void inv_sort(void)
{
    slot_t *bag = &P.inv[9];
    const int n = INV_N - 9;
    for (int i = 0; i < n; i++)
        for (int j = i + 1; j < n && bag[i].n && bag[i].n < 64 && stacks(bag[i].id); j++) {
            if (!bag[j].n || bag[j].id != bag[i].id) continue;
            int k = 64 - bag[i].n < bag[j].n ? 64 - bag[i].n : bag[j].n;
            bag[i].n = (uint8_t)(bag[i].n + k); bag[j].n = (uint8_t)(bag[j].n - k);
            if (!bag[j].n) bag[j] = (slot_t){0, 0, 0};
        }
    for (int i = 1; i < n; i++) {                          /* insertion sort: 27 slots */
        slot_t t = bag[i];
        int j = i;
        while (j > 0 && sorts_before(&t, &bag[j - 1])) { bag[j] = bag[j - 1]; j--; }
        bag[j] = t;
    }
}

/* A whole slot, as it is (a worn tool stays worn), into an inventory (the
   player's or a grave's): onto stacks of the same, then into empty slots. */
int inv_put(slot_t *inv, slot_t *s)
{
    for (int i = 0; i < INV_N && s->n && stacks(s->id); i++) {
        slot_t *d = &inv[i];
        if (d->n && d->id == s->id && d->n < 64) {
            int k = 64 - d->n < s->n ? 64 - d->n : s->n;
            d->n = (uint8_t)(d->n + k); s->n = (uint8_t)(s->n - k);
            if (inv == P.inv) slot_gained(i);
        }
    }
    for (int i = 0; i < INV_N && s->n; i++)
        if (!inv[i].n) { inv[i] = *s; s->n = 0; if (inv == P.inv) slot_gained(i); }
    if (!s->n) *s = (slot_t){0, 0, 0};
    return s->n;
}

int inv_count(int id)
{
    int n = 0;
    for (int i = 0; i < INV_N; i++) if (P.inv[i].n && P.inv[i].id == id) n += P.inv[i].n;
    return n;
}

void inv_take(int id, int n)
{
    for (int i = INV_N - 1; i >= 0 && n; i--) {             /* backpack first, then the hotbar */
        slot_t *s = &P.inv[i];
        if (!s->n || s->id != id) continue;
        int k = s->n < n ? s->n : n;
        s->n = (uint8_t)(s->n - k); n -= k;
        if (!s->n) s->id = 0;
    }
}

/* A recipe some gift teaches: known only in a world where its light was lit. */

bool can_craft(int r)
{
    for (int k = 0; k < 3; k++)
        if (recipes[r].in[k][1] && inv_count(recipes[r].in[k][0]) < recipes[r].in[k][1]) return false;
    return true;
}

void craft(int r)
{
    for (int k = 0; k < 3; k++) if (recipes[r].in[k][1]) { inv_take(recipes[r].in[k][0], recipes[r].in[k][1]); tally_spent(recipes[r].in[k][0], recipes[r].in[k][1]); }
    inv_add(recipes[r].out, recipes[r].n);
    tally_crafted(recipes[r].out); trail(TK_CRAFT, recipes[r].out);
}

/* ---------- chests: loot is a function of the chest's position ----------
 * A plain chest: coal, iron, food, seeds, sometimes a gem or a sword, and 1 in 16
 * a jackpot (three sky gems). A wonder's chest: richer, with what its place is
 * known for, and 1 in 3 a hat not had yet (a golden wonder's always): a surprise,
 * never promised, so finding hats stays a find. What it gave is listed (out). */

static int nlo;
static loot_t *lo;

static void take(int id, int n)
{
    if (n <= 0) return;
    int got = n - inv_add(id, n);
    if (got && nlo < LOOT_N) { lo[nlo].id = (uint8_t)id; lo[nlo].n = (uint8_t)got; nlo++; }
}

int chest_loot(int x, int y, int z, loot_t *out, bool *jackpot)
{
    uint32_t r = hash4(x, y, z, 81);
    wonder_t w;
    lo = out; nlo = 0; *jackpot = false;
    bool wonder = wonder_at(x, z, &w) && !w.nochest && x == w.ax + w.kx && y == w.ky && z == w.az + w.kz;
    if (!wonder) {
        take(I_COAL, 2 + (int)(r % 5));
        take(I_IRON, 1 + (int)((r >> 4) % 3));
        take(I_BREAD, 1 + (int)((r >> 8) % 2));
        if ((r >> 10) % 2) take(I_APPLE, 1 + (int)((r >> 11) % 2));
        take(I_SEEDS, 2 + (int)((r >> 13) % 3));
        if ((r >> 16) % 2) take(SAPLING, 1 + (int)((r >> 17) % 2));
        if ((r >> 19) % 4 == 0) take(I_GEM, 1);
        if ((r >> 22) % 3 == 0) take(I_SWORD2, 1);
        if ((r >> 25) % 16 == 0) { take(I_GEM, 3); *jackpot = true; }
        return nlo;
    }
    take(I_IRON, 3 + (int)(r % 4));
    take(I_GEM, 1 + (int)((r >> 3) % 2) + (w.gold ? 2 : 0));
    switch (w.kind) {                      /* what the place is known for */
    case WK_ISLAND: take(SAPLING, 2); take(I_APPLE, 3); take(FLOWER_R + (int)(r >> 6) % 4, 4); break;
    case WK_RUIN:   take(I_BUCKET, 1); take(STONEBRICK, 16); break;
    case WK_TREE:   take(I_APPLE, 4); take(SAPLING, 3); take(I_SEEDS, 6); break;
    case WK_TEMPLE: take(SANDSTONE, 16); take(GLASS, 8); break;
    case WK_SPIRE:  take(ICE, 16); take(I_COOKED_MEAT, 3); break;
    default:        take(TORCH, 12); take(I_BREAD, 3); break;
    }
    if ((r >> 12) % 16 == 0) { take(I_GEM, 3); *jackpot = true; }
    return nlo;
}
