/*
 * coop.c - two players, on one Wi-Fi or through tools/relay.c (LK_COOP builds: the Mac game). One opens their world (pause, PLAY TOGETHER),
 * the other picks JOIN A FRIEND on the title and is let in by a yes. The world stays the host's: the friend starts
 * the same seed in a world with no slot and asks for each region's changes as its own window reaches it; every block
 * change goes both ways and is sent again until the other says it came. svc_net (UDP). Mobs are not shared.
 * Give: use (right click) on the other with an item offers one; they use on you to take it (no popup to spam).
 * Fight: hits count only when both switched it on.
 */
#include "lightkeep.h"
#ifdef LK_COOP
#include "svc_net.h"
#include <math.h>
#include <stdlib.h>
uint32_t hal_time_us(void);

#define PORT 47000                 /* and PORT + 1: two copies on one computer */
#define MAGIC 0x4C4B4334u          /* "LKC4" */
#define NCHG 96                    /* changes in one packet of a region */
enum { M_FIND = 1, M_HERE, M_ASK, M_YES, M_NO, M_BYE, M_POS, M_BLOCK, M_ACK, M_TAKE, M_GIVE, M_HIT, M_WANT, M_REG, M_BAG };
typedef struct { uint32_t magic, id, to; int32_t type, b; float x, y, z, yaw; uint32_t sent, echo, held, tod, day; int32_t offer, fight, dur; uint32_t seq, act; float lx, ly, lz; uint32_t who; char pname[8]; int32_t hood; } msg_t;   /* to: whom it is for (0: anyone) */
typedef struct { msg_t h; meta_t m; } yes_t;
typedef struct { msg_t h; bag_t bag; } bagmsg_t;
typedef struct { msg_t h; int16_t rx, rz; int32_t from, total, n; svc_change_t c[NCHG]; } reg_t;
enum { A_PUSH = 1 << 16, A_HURT = 1 << 17, A_RAFT = 1 << 18, A_EAT = 1 << 19, A_LINE = 1 << 20, A_SLEEP = 1 << 21 };
_Static_assert(sizeof(reg_t) <= NET_PKT_MAX && sizeof(yes_t) <= NET_PKT_MAX, "a message is one packet");

friend_t coop_friends[NFRIEND];
static struct { uint32_t who; char name[8]; } ask;   /* who is at the door */
static int mode;                   /* COOP_* */
static bool got_bag;               /* (guest) the host sent what I carried last time: only then do I report what I carry */
static int offer, offer_t, fight, looking;
static uint32_t got_us, got_at;    /* the other's last send time, and when it came: echoed back for their ping */
static int ping_ms = -1;
static uint32_t id, mate, asker;   /* mate: the one playing with us; asker: waiting for the host's yes */
/* Far apart: LK_RELAY="a.b.c.d:port" names a relay, and the two meet there under the host's code. */
static uint32_t relay_ip;
static uint16_t relay_port;
static char room[5];               /* the code; empty: this Wi-Fi only */
static bool via_relay, ask_far;    /* the other is reached through the relay only; the one asking came through it */
static int heard;                  /* frames since the relay answered */
static int port, quiet, seen, idle;    /* quiet: applying the other's block, do not send it back; seen: frames the peer stays drawn; idle: frames with nothing from the mate */
static msg_t peer;
static float sx, sy, sz, syaw;      /* where the other is drawn: eased toward `peer`, so a late or missing packet does not show */
static float bot_turn;             /* the demo: the body the other sees turns, while this window keeps looking at them */
static float home[3];              /* where the two met: the demo's arena */

#define NFOUND 4
static struct { uint32_t id; int age; char name[9]; } found[NFOUND];   /* open worlds heard on the network */

#define NOUT 64
static struct { msg_t m; bool on; int t; } out[NOUT];   /* block changes not yet answered: sent again */
#define NWANT 48
static struct { int16_t rx, rz; int32_t from; bool on; } want[NWANT];   /* (guest) regions still to come from the host */

static void post(msg_t *m)
{
    static uint32_t seq;
    int n = m->type == M_YES ? (int)sizeof(yes_t) : m->type == M_BAG ? (int)sizeof(bagmsg_t) : m->type == M_REG ? (int)sizeof(reg_t) : (int)sizeof *m;
    m->magic = MAGIC; m->id = id; m->who = S.who; memcpy(m->pname, S.pname, 8); m->hood = S.hood; if (m->type != M_BLOCK) m->seq = ++seq;
    if (room[0] && (via_relay || !mate)) svc_net_send(relay_ip, relay_port, m, n);
    if (via_relay) return;
    for (int p = PORT; p <= PORT + 1; p++) {
        svc_net_broadcast((uint16_t)p, m, n);
        if (p != port) svc_net_send(NET_IP(127, 0, 0, 1), (uint16_t)p, m, n);
    }
}
static void say(int type, uint32_t to) { msg_t m = {0}; m.type = type; m.to = to; post(&m); }

static void relay_read(void)
{
#ifdef LK_RELAY
    const char *s = LK_RELAY;      /* a board has no environment: cmake -DLK_RELAY=a.b.c.d:port */
#else
    const char *s = getenv("LK_RELAY");
#endif
    if (!s) return;
    uint32_t v[5] = {0};
    for (int i = 0; i < 5; i++) {
        char *end;
        v[i] = (uint32_t)strtoul(s, &end, 10);
        if (end == s || (i < 4 && !*end)) return;
        s = end + 1;
    }
    relay_ip = NET_IP(v[0], v[1], v[2], v[3]); relay_port = (uint16_t)v[4];
}
bool coop_far(void) { if (!relay_ip) relay_read(); return relay_ip != 0; }
const char *coop_code(void) { return room; }
bool coop_relay_lost(void) { return room[0] && heard > 3 * TARGET_FPS; }
void coop_join_code(const char *c)
{
    if (mode != COOP_SEEK || !coop_far()) return;
    memcpy(room, c, 4); room[4] = 0; via_relay = true; heard = 0;
    memset(found, 0, sizeof found);
}

static bool net_up(void)           /* join once, then take the first free port */
{
    static bool joined;
    if (port) return true;
    if (!joined) { joined = true; svc_net_join(); }
    if (svc_net_status() != NET_UP) return false;
    port = svc_net_open(PORT) ? PORT : svc_net_open(PORT + 1) ? PORT + 1 : 0;
    if (!port) return false;
    id = (svc_net_ip() * 31u + (uint32_t)port) ^ (hal_time_us() << 8);
    id |= 1u;
    if (!S.who) {                                  /* this copy's own number, made once: two players may share a name */
        S.who = ((hal_time_us() * 2654435761u) ^ (svc_net_ip() << 3) ^ (svc_today() << 16)) | 1u;
        settings_save();
    }
    return true;
}

static void forget(void)
{
    mate = asker = 0; seen = 0; offer_t = 0; fight = 0; ping_ms = -1; got_us = 0; home[1] = 0; bot_turn = 0;
    room[0] = 0; via_relay = ask_far = false; heard = 0;
    got_bag = false; memset(out, 0, sizeof out); memset(want, 0, sizeof want); memset(found, 0, sizeof found);
}

int coop_mode(void) { return mode; }
void coop_open(void)
{
    if (mode != COOP_OFF) return;
    forget(); mode = COOP_HOST;
    if (!coop_far()) return;
    uint32_t r = (hal_time_us() ^ (M.seed * 2654435761u)) * 2654435761u;
    for (int i = 0; i < 4; i++) room[i] = code_chars[(r >> (i * 5 + 7)) & 31];
}
void coop_seek(void) { if (mode == COOP_OFF) { forget(); mode = COOP_SEEK; } }
void coop_stop(void)
{
    if (port && mate) say(M_BYE, mate);
    mode = COOP_OFF; forget();
}
int coop_found(void) { int n = 0; while (n < NFOUND && found[n].id) n++; return n; }
const char *coop_found_name(int i) { return found[i].name; }
void coop_ask(int i)
{
    if (mode != COOP_SEEK || i >= coop_found()) return;
    mate = found[i].id; mode = COOP_WAIT; idle = 0;
    say(M_ASK, mate);
}
bool coop_asked(void) { return mode == COOP_HOST && asker; }

void name_text(char out[9], const char in[8])
{
    int n = 0;
    while (n < 8 && in[n]) n++;
    while (n && in[n - 1] == ' ') n--;
    memcpy(out, in, (size_t)n); out[n] = 0;
}
const char *coop_asker_name(void)
{
    static char t[16];
    char n[9];
    bool known = false, same = false;
    for (int i = 0; i < NFRIEND; i++) {
        if (coop_friends[i].who == ask.who) known = true;
        else if (coop_friends[i].who && !memcmp(coop_friends[i].name, ask.name, 8)) same = true;
    }
    name_text(n, ask.name);
    ui_fmt(t, sizeof t, "%s%s", !known && same ? "NEW: " : "", n);
    return t;
}
const char *coop_peer_name(void)
{
    static char n[9];
    name_text(n, peer.pname);
    return seen ? n : "";
}
int coop_peer_hood(void) { return (int)((unsigned)peer.hood % HOOD_N); }

static void welcome(void)          /* the host's yes, and what the friend needs to make the same world */
{
    yes_t y; memset(&y, 0, sizeof y);
    y.h.type = M_YES; y.h.to = mate; y.h.x = P.x; y.h.y = P.y; y.h.z = P.z; y.m = M;
    post(&y.h);
    bagmsg_t g; memset(&g, 0, sizeof g); g.h.type = M_BAG; g.h.to = mate; {                                    /* this friend's items: found by their number, moved to the front */
        int k = 0;
        while (k < NFRIEND - 1 && coop_friends[k].who != ask.who) k++;   /* (none: the oldest makes room) */
        friend_t f = coop_friends[k];
        if (f.who != ask.who) memset(&f, 0, sizeof f);
        f.who = ask.who; memcpy(f.name, ask.name, 8);
        memmove(coop_friends + 1, coop_friends, (size_t)k * sizeof f);
        coop_friends[0] = f;
    }
    g.bag = coop_friends[0].bag;
    post(&g.h);
}
void coop_answer(bool yes)
{
    if (!coop_asked()) return;
    if (!yes) say(M_NO, asker);
    else { mate = asker; via_relay = ask_far; idle = 0; home[0] = P.x; home[1] = P.y; home[2] = P.z; welcome(); }
    asker = 0;
}

static void lost(const char *why)  /* the other is gone: the guest has no world without the host */
{
    int was = mode;
    if (was == COOP_HOST) { mate = 0; via_relay = false; seen = 0; fight = 0; memset(out, 0, sizeof out); }
    else { mode = COOP_OFF; forget(); if (was == COOP_GUEST && in_world) quit_to_title_fade(); }
    toast_now("PLAY TOGETHER", why);   /* answer */
}

void coop_change(int x, int y, int z, int b)   /* world.c: a block of this world changed (b as the change table holds it) */
{
    if (!mate || quiet || !in_world || (mode != COOP_HOST && mode != COOP_GUEST)) return;
    static uint32_t seq;
    int k = -1, old = 0;
    for (int i = 0; i < NOUT; i++) {
        if (out[i].on && (int)out[i].m.x == x && (int)out[i].m.y == y && (int)out[i].m.z == z) { k = i; break; }   /* the cell's newest only */
        if (!out[i].on) k = i;
        if (out[i].m.seq < out[old].m.seq) old = i;
    }
    if (k < 0) k = old;
    msg_t *m = &out[k].m;
    memset(m, 0, sizeof *m);
    m->type = M_BLOCK; m->to = mate; m->b = b; m->x = (float)x; m->y = (float)y; m->z = (float)z; m->seq = ++seq;
    out[k].on = true; out[k].t = 6;
    post(m);
}

void coop_want_region(int rx, int rz)          /* world.c: the guest's window reached a region: ask the host for its changes */
{
    if (mode != COOP_GUEST) return;
    int k = -1;
    for (int i = 0; i < NWANT; i++) {
        if (want[i].on && want[i].rx == rx && want[i].rz == rz) return;
        if (!want[i].on && k < 0) k = i;
    }
    if (k >= 0) { want[k].rx = (int16_t)rx; want[k].rz = (int16_t)rz; want[k].from = 0; want[k].on = true; }
}

static void take_packet(const uint8_t *buf, int n, bool far)
{
    msg_t m; memcpy(&m, buf, sizeof m);
    if (m.magic != MAGIC || m.id == id || (m.to && m.to != id)) return;
    if (via_relay && !far) return;          /* one way only, so nothing arrives twice out of order */
    if (m.type == M_FIND) { if (mode == COOP_HOST && in_world && !mate) { msg_t h = {0}; h.type = M_HERE; h.to = m.id; post(&h); } return; }
    if (m.type == M_HERE) {
        if (mode != COOP_SEEK) return;
        int k = 0;
        while (k < NFOUND - 1 && found[k].id && found[k].id != m.id) k++;
        found[k].id = m.id; found[k].age = 0; name_text(found[k].name, m.pname);
        return;
    }
    if (m.type == M_ASK) {
        if (mode == COOP_HOST && m.id == mate) welcome();                   /* (the yes was lost) */
        else if (mode == COOP_HOST && !mate && in_world) {
            bool fresh = asker != m.id;
            asker = m.id; ask_far = far; ask.who = m.who; memcpy(ask.name, m.pname, 8);
            if (fresh) { char t[32]; ui_fmt(t, sizeof t, "%s ASKS TO JOIN", coop_asker_name()); toast_now(t, "PAUSE, PLAY TOGETHER"); /* answer */ }
        }
        return;
    }
    if (m.id != mate) return;                                               /* only the one we play with */
    idle = 0;
    static uint32_t last;       /* the same packet comes twice (broadcast and direct): take it once */
    if (m.type != M_BLOCK && m.type != M_POS) { if (m.seq == last) return; last = m.seq; }
    if (m.type == M_YES && mode == COOP_WAIT && n >= (int)sizeof(yes_t)) {
        yes_t y; memcpy(&y, buf, sizeof y);
        mode = COOP_GUEST;
        quiet = 1; coop_start(&y.m, m.x, m.y, m.z); quiet = 0;          /* (quiet: what a new world plants at its start stays here) */
        home[0] = m.x; home[1] = m.y; home[2] = m.z;
    }
    else if (m.type == M_BAG && n >= (int)sizeof(bagmsg_t)) {
        bagmsg_t g; memcpy(&g, buf, sizeof g);
        if (mode == COOP_HOST) coop_friends[0].bag = g.bag;
        else if (mode == COOP_GUEST && !got_bag) {
            got_bag = true;
            if (g.bag.has) { memcpy(P.inv, g.bag.inv, sizeof P.inv); P.hp = g.bag.hp; P.food = g.bag.food; }
        }
    }
    else if (m.type == M_NO && mode == COOP_WAIT) lost("THEY SAID NO");
    else if (m.type == M_BYE) lost("YOUR FRIEND LEFT");
    else if (m.type == M_POS) {
        uint32_t now = hal_time_us();
        if (!seen) sx = m.x, sy = m.y, sz = m.z, syaw = m.yaw;
        peer = m; seen = 3 * TARGET_FPS; got_us = m.sent; got_at = now;
        if (m.echo) { int ms = (int)((now - m.echo - m.held) / 1000u); ping_ms = ping_ms < 0 ? ms : (ping_ms * 3 + ms) / 4; }
        if (in_world && mode == COOP_GUEST && (M.day != m.day || (M.tod > m.tod ? M.tod - m.tod : m.tod - M.tod) > TARGET_FPS)) { M.day = m.day; M.tod = m.tod; }   /* one clock: the host's */
    }
    else if (m.type == M_BLOCK) {
        if (!in_world) return;
        quiet = 1; world_coop_set((int)m.x, (int)m.y, (int)m.z, m.b); quiet = 0;
        msg_t a = {0}; a.type = M_ACK; a.to = mate; a.b = (int)m.seq; post(&a);
    }
    else if (m.type == M_ACK) { for (int i = 0; i < NOUT; i++) if (out[i].on && out[i].m.seq == (uint32_t)m.b) out[i].on = false; }
    else if (m.type == M_WANT && mode == COOP_HOST && in_world) {
        reg_t r; memset(&r, 0, sizeof r);
        r.h.type = M_REG; r.h.to = mate; r.rx = (int16_t)(int)m.x; r.rz = (int16_t)(int)m.z; r.from = m.b;
        r.total = world_coop_region(r.rx, r.rz, r.from, r.c, NCHG);
        r.n = r.total - r.from; if (r.n > NCHG) r.n = NCHG;
        if (r.n < 0) r.n = 0;
        post(&r.h);
    }
    else if (m.type == M_REG && mode == COOP_GUEST && n >= (int)sizeof(reg_t) && in_world) {
        reg_t r; memcpy(&r, buf, sizeof r);
        for (int i = 0; i < NWANT; i++) {
            if (!want[i].on || want[i].rx != r.rx || want[i].rz != r.rz || want[i].from != r.from) continue;
            quiet = 1;
            for (int j = 0; j < r.n && j < NCHG; j++) world_coop_set(r.rx * 32 + (r.c[j].xz & 31), r.c[j].y, r.rz * 32 + (r.c[j].xz >> 5), r.c[j].block);
            quiet = 0;
            want[i].from += r.n;
            if (want[i].from >= r.total) want[i].on = false;
        }
    }
    else if (m.type == M_TAKE) {
        slot_t *s = &P.inv[P.sel];
        if (offer_t && m.b == offer && s->n && s->id == offer) {
            msg_t g = {0}; g.type = M_GIVE; g.to = mate; g.b = offer; g.dur = s->dur; post(&g);
            if (!--s->n) *s = (slot_t){0};
            offer_t = 0; toast_now("GIVEN", items[offer].name);
        }
    }
    else if (m.type == M_GIVE) {
        int i = 0;
        while (i < INV_N && P.inv[i].n) i++;
        if (m.dur && i < INV_N) P.inv[i] = (slot_t){(uint8_t)m.b, 1, (uint16_t)m.dur};   /* a tool keeps its wear */
        else inv_add(m.b, 1);
        toast_now("GOT", items[m.b].name);
    }
    else if (m.type == M_HIT) { if (fight && in_world) player_hurt(m.b, m.x, m.z, HC_BITE); }
}

void coop_tick(void)
{
    if (mode == COOP_OFF || !net_up()) return;
    static uint32_t n;
    n++;
    svc_net_poll();
    static union { uint8_t b[NET_PKT_MAX]; uint32_t align; } in;
    uint32_t ip; uint16_t from;
    for (int len; (len = svc_net_recv(in.b, sizeof in.b, &ip, &from)) > 0;) {
        bool far = relay_ip && ip == relay_ip && from == relay_port;
        if (far && len == 8 && !memcmp(in.b, "LKR1", 4)) heard = 0;
        else if (len >= (int)sizeof(msg_t)) take_packet(in.b, len, far);
    }
    if (room[0]) {
        heard++;
        if (n % TARGET_FPS == 1) { char hi[8] = "LKR1"; memcpy(hi + 4, room, 4); svc_net_send(relay_ip, relay_port, hi, 8); }
    }
    if (mode == COOP_SEEK) {
        if (n % 15 == 1) say(M_FIND, 0);
        for (int i = 0; i < NFOUND; i++)
            if (found[i].id && ++found[i].age > 3 * TARGET_FPS) { for (int j = i; j < NFOUND - 1; j++) found[j] = found[j + 1]; found[NFOUND - 1].id = 0; }
        return;
    }
    if (mode == COOP_WAIT) { if (n % 15 == 0) say(M_ASK, mate); if (++idle > 60 * TARGET_FPS) lost("NO ANSWER"); return; }
    if (!in_world) { coop_stop(); return; }                  /* left the world: it closes */
    if (seen) seen--;
    if (mate && ++idle > 8 * TARGET_FPS) { lost("THE CONNECTION DROPPED"); return; }
    if (!mate) return;
    if (mode == COOP_GUEST && !got_bag && n % 15 == 0) say(M_ASK, mate);   /* (lost on the way: the host says it again) */
    if (mode == COOP_GUEST && got_bag && n % TARGET_FPS == 0 && P.hp > 0) {             /* what I carry, kept in their world for next time */
        bagmsg_t g; memset(&g, 0, sizeof g);
        g.h.type = M_BAG; g.h.to = mate; g.bag.has = 1; g.bag.hp = (int16_t)P.hp; g.bag.food = (int16_t)P.food; memcpy(g.bag.inv, P.inv, sizeof g.bag.inv);
        post(&g.h);
    }
    if (seen) {
        float k = fabsf(peer.x - sx) + fabsf(peer.y - sy) + fabsf(peer.z - sz) > 4.0f ? 1.0f : 0.5f;   /* far: jump, do not slide */
        sx += (peer.x - sx) * k; sy += (peer.y - sy) * k; sz += (peer.z - sz) * k;
        syaw += remainderf(peer.yaw - syaw, 6.2831853f) * k;
    }
    for (int i = 0; i < NOUT; i++) if (out[i].on && !--out[i].t) { out[i].t = 6; post(&out[i].m); }
    if (mode == COOP_GUEST && n % 2 == 0)        /* one question a time: the answers fit the packet queue */
        for (int i = 0; i < NWANT; i++)
            if (want[i].on) { msg_t w = {0}; w.type = M_WANT; w.to = mate; w.x = (float)want[i].rx; w.z = (float)want[i].rz; w.b = want[i].from; post(&w); break; }
    if (offer_t && (!P.inv[P.sel].n || P.inv[P.sel].id != offer)) offer_t = 0;   /* put away: withdrawn */
    else if (offer_t) offer_t--;
    msg_t me = {0};             /* every frame: 30 a second */
    me.type = M_POS; me.to = mate; me.x = P.x; me.y = P.y; me.z = P.z; me.yaw = P.yaw + bot_turn;
    me.tod = M.tod; me.day = M.day; me.offer = offer_t ? offer : 0; me.fight = fight;
    float ten, slack;
    int sw = P.swing_t ? P.swing_t : crack_stage ? ((M.frames & 15) < 8 ? 9 : 4) : 0;   /* digging: up and down */
    me.act = (uint32_t)(P.inv[P.sel].n ? P.inv[P.sel].id : 0) | (uint32_t)(P.push_t ? P.push_t : sw) << 12 | (P.push_t ? A_PUSH : 0u)
           | (P.hurt_t ? A_HURT : 0u) | (raft_safe() ? A_RAFT : 0u) | (P.eat_t ? A_EAT : 0u);
    if (fish_line(&me.lx, &me.ly, &me.lz, &ten, &slack)) me.act |= A_LINE;
    { int x, y, z; if (sleeping_at(&x, &y, &z)) { me.act = (me.act & ~(uint32_t)A_LINE) | A_SLEEP; me.lx = (float)x; me.ly = (float)y; me.lz = (float)z; } }   /* the line's end carries the bed */
    me.sent = hal_time_us() | 1u; me.echo = got_us; me.held = me.sent - got_at;
    post(&me);
}

void coop_fight_toggle(void) { fight = !fight; }
int coop_fight(void) { return fight; }

/* The crosshair on the other one: use gives or takes, break hits. Returns the buttons it used up. */
uint16_t coop_press(uint16_t pressed, uint16_t held, float dx, float dy, float dz, float wall)
{
    float vx = sx - P.x, vy = sy + 0.9f - (P.y + 1.6f), vz = sz - P.z;   /* aim at what is drawn */
    float t = vx * dx + vy * dy + vz * dz;
    float off = vx * vx + vy * vy + vz * vz - t * t;
    if (!seen || t <= 0 || t > 3.5f || t > wall + 0.5f || off > 0.8f) { looking = 0; return 0; }
    if (peer.offer && !looking) { toast_now("USE TO TAKE", items[peer.offer].name); looking = 1; }   /* answer: you looked */
    uint16_t used = 0;
    if (held & BTN_L) used |= BTN_L;
    if (pressed & BTN_L) {
        if (peer.offer) { msg_t m = {0}; m.type = M_TAKE; m.to = mate; m.b = peer.offer; post(&m); }
        else if (P.inv[P.sel].n) { offer = P.inv[P.sel].id; offer_t = 10 * TARGET_FPS; toast_now("YOU OFFER", items[offer].name); }
    }
    if (fight && peer.fight && (held & BTN_R)) {
        used |= BTN_R;
        int id2 = P.inv[P.sel].n ? P.inv[P.sel].id : 0;
        if ((pressed & BTN_R) || P.atk_t >= weapon_charge(id2)) {
            msg_t m = {0}; m.type = M_HIT; m.to = mate; m.b = hit_damage(id2, P.atk_t); m.x = dx; m.z = dz; post(&m);
            P.swing_t = 10; P.atk_t = 0; sfx(SFX_SWING);
        }
    }
    return used;
}

/* A stress demo (LK_BOT=1, and build/coop-check): a flat floor, both walk a circle opposite each other and each places
 * and breaks blocks in its own row, `toggles` times (0: for ever). Both work out the same arena, so it is not sent. */
void coop_bot(int toggles)
{
    static int f, cx, cy, cz;
    if (!seen || !in_world) return;
    int me = coop_me() - 1;
    if (!f) {
        cx = (int)floorf(home[0]); cz = (int)floorf(home[2]); cy = (int)home[1] + 3;
        quiet = 1;
        for (int x = -6; x <= 6; x++) for (int z = -6; z <= 6; z++)
            for (int y = 0; y < 5; y++) set_block(cx + x, cy + y, cz + z, y ? AIR : PLANKS);
        quiet = 0;
    }
    f++;
    float a = (float)f * 0.04f + (float)me * 3.14159f;
    P.x = (float)cx + 0.5f + fcos(a) * 2.5f; P.z = (float)cz + 0.5f + fsin(a) * 2.5f; P.y = (float)cy + 1.0f; P.vy = 0;
    P.yaw = atan2f(peer.z - P.z, peer.x - P.x); P.pitch = -0.2f;
    bot_turn = (float)f * 0.035f;          /* a full turn in 6 s */
    int k = f / 6 - 5;
    if (f % 6 == 0 && k >= 0 && (!toggles || k < toggles)) {
        int i = k % 20;                     /* a ring of 20 cells, 5 blocks out */
        float c = (float)i * 0.314159f;
        set_block(cx + (int)lroundf(fcos(c) * 5), cy + 1 + me, cz + (int)lroundf(fsin(c) * 5), (k / 20) & 1 ? AIR : me ? TORCH : COBBLE);
    }
}

bool coop_peer_act(coop_act_t *a)
{
    if (!seen) return false;
    uint32_t v = peer.act;
    *a = (coop_act_t){(int)(v & 0xFFF), (int)(v >> 12 & 15), v & A_PUSH, v & A_HURT, v & A_RAFT, v & A_EAT, v & A_LINE, v & A_SLEEP, peer.lx, peer.ly, peer.lz};
    if (a->id >= NITEM) a->id = 0;
    return true;
}
bool coop_peer(float *x, float *y, float *z, float *yaw)
{
    if (!seen) return false;
    *x = sx; *y = sy; *z = sz; *yaw = syaw;
    return true;
}
uint32_t coop_sig(void)            /* what the view must be redrawn for: the other one, to a tenth of a block */
{
    if (!seen) return 0;
    return ((uint32_t)(int)(sx * 20) * 73856093u ^ (uint32_t)(int)(sy * 20) * 19349663u ^ (uint32_t)(int)(sz * 20) * 83492791u ^ (uint32_t)(int)(syaw * 32) ^ peer.act * 2654435761u ^ (uint32_t)(int)((peer.lx + peer.ly + peer.lz) * 20) * 40503u) | 1u;
}
uint32_t coop_menu_sig(void) { return (uint32_t)mode * 31u + (uint32_t)coop_found() * 961u + (mate ? 7u : 0) + (asker ? 13u : 0) + (seen ? (uint32_t)ping_ms << 8 : 0) + (uint32_t)fight * 5u + (uint32_t)room[0] * 131u + (coop_relay_lost() ? 17u : 0); }

int coop_ping(void) { return seen ? ping_ms : -1; }
int coop_me(void) { return mode == COOP_GUEST ? 2 : 1; }
#endif
