/*
 * coop.c - a first two-player link (LK_COOP builds only): both start the same world, send where they are and each
 * block they change over svc_net (UDP), and draw the other one. A try, not finished: a lost packet is not sent again,
 * a change far from the other player is dropped, and mobs and chests are not shared.
 * Give: use (right click) on the other with an item offers one; they use on you to take it (no popup to spam).
 * Fight: hits count only when both switched it on (the Players screen).
 */
#include "lightkeep.h"
#ifdef LK_COOP
#include "svc_net.h"
#include <math.h>
#include <stdlib.h>
uint32_t hal_time_us(void);

#define PORT 47000                 /* and PORT + 1: two copies on one computer */
enum { M_POS = 1, M_BLOCK, M_TAKE, M_GIVE, M_HIT };
typedef struct { uint32_t magic, id; int32_t type, b; float x, y, z, yaw; uint32_t sent, echo, held, tod, day; int32_t offer, fight, dur; uint32_t seq; } msg_t;   /* offer: the item held out; fight: fighting is on */
static int offer, offer_t, fight, looking;
static uint32_t got_us, got_at;    /* the other's last send time, and when it came: echoed back for their ping */
static int ping_ms = -1;
#define MAGIC 0x4C4B4331u          /* "LKC1" */

static uint32_t id;
static int port, quiet, seen;      /* quiet: applying the other's block, do not send it back; seen: frames the peer stays drawn */
static msg_t peer;
static float sx, sy, sz, syaw;      /* where the other is drawn: eased toward `peer`, so a late or missing packet does not show */
static float bot_turn;             /* the demo: the body the other sees turns, while this window keeps looking at them */
static float home[3];              /* where this world started (the same for both): the demo's arena */

static void post(msg_t *m)
{
    static uint32_t seq;
    m->magic = MAGIC; m->id = id; m->seq = ++seq;
    for (int p = PORT; p <= PORT + 1; p++) {
        svc_net_broadcast((uint16_t)p, m, sizeof *m);
        if (p != port) svc_net_send(NET_IP(127, 0, 0, 1), (uint16_t)p, m, sizeof *m);
    }
}

void coop_block(int x, int y, int z, int b)
{
    if (!port || quiet || !in_world) return;
    msg_t m = {0};
    m.type = M_BLOCK; m.b = b; m.x = (float)x; m.y = (float)y; m.z = (float)z;
    post(&m);
}

void coop_tick(void)
{
    static uint32_t n;             /* joined once */
    if (!port) {                   /* join, then take the first free port */
        if (!n++) svc_net_join();
        if (svc_net_status() != NET_UP) return;
        port = svc_net_open(PORT) ? PORT : svc_net_open(PORT + 1) ? PORT + 1 : 0;
        if (!port) return;
        id = svc_net_ip() * 31u + (uint32_t)port;
    }
    if (in_world && !home[1]) { home[0] = P.x; home[1] = P.y; home[2] = P.z; }
    svc_net_poll();
    msg_t m;
    while (svc_net_recv(&m, sizeof m, NULL, NULL) == (int)sizeof m) {
        if (m.magic != MAGIC || m.id == id) continue;
        static uint32_t last;       /* the same packet comes twice (broadcast and direct): take it once */
        if (m.seq == last) continue;
        last = m.seq;
        if (m.type == M_POS) {
            uint32_t now = hal_time_us();
            if (!seen) sx = m.x, sy = m.y, sz = m.z, syaw = m.yaw;
            peer = m; seen = 3 * TARGET_FPS; got_us = m.sent; got_at = now;
            if (m.echo) { int ms = (int)((now - m.echo - m.held) / 1000u); ping_ms = ping_ms < 0 ? ms : (ping_ms * 3 + ms) / 4; }
            if (in_world && port != PORT && (M.day != m.day || (M.tod > m.tod ? M.tod - m.tod : m.tod - M.tod) > TARGET_FPS)) { M.day = m.day; M.tod = m.tod; }   /* one clock: the first one's */
        }
        else if (m.type == M_TAKE) {
            slot_t *s = &P.inv[P.sel];
            if (offer_t && m.b == offer && s->n && s->id == offer) {
                msg_t g = {0}; g.type = M_GIVE; g.b = offer; g.dur = s->dur; post(&g);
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
        else if (in_world) { quiet = 1; set_block((int)m.x, (int)m.y, (int)m.z, m.b); quiet = 0; }
    }
    if (seen) seen--;
    if (getenv("LK_BOT")) coop_bot(0);
    if (seen) {
        float k = fabsf(peer.x - sx) + fabsf(peer.y - sy) + fabsf(peer.z - sz) > 4.0f ? 1.0f : 0.5f;   /* far: jump, do not slide */
        sx += (peer.x - sx) * k; sy += (peer.y - sy) * k; sz += (peer.z - sz) * k;
        syaw += remainderf(peer.yaw - syaw, 6.2831853f) * k;
    }
    if (offer_t && (!P.inv[P.sel].n || P.inv[P.sel].id != offer)) offer_t = 0;   /* put away: withdrawn */
    else if (offer_t) offer_t--;
    if (in_world) {             /* every frame: 30 a second */
        msg_t me = {0};
        me.type = M_POS; me.x = P.x; me.y = P.y; me.z = P.z; me.yaw = P.yaw + bot_turn;
        me.tod = M.tod; me.day = M.day; me.offer = offer_t ? offer : 0; me.fight = fight;
        me.sent = hal_time_us() | 1u; me.echo = got_us; me.held = me.sent - got_at;
        post(&me);
    }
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
        if (peer.offer) { msg_t m = {0}; m.type = M_TAKE; m.b = peer.offer; post(&m); }
        else if (P.inv[P.sel].n) { offer = P.inv[P.sel].id; offer_t = 10 * TARGET_FPS; toast_now("YOU OFFER", items[offer].name); }
    }
    if (fight && peer.fight && (held & BTN_R)) {
        used |= BTN_R;
        int id2 = P.inv[P.sel].n ? P.inv[P.sel].id : 0;
        if ((pressed & BTN_R) || P.atk_t >= weapon_charge(id2)) {
            msg_t m = {0}; m.type = M_HIT; m.b = hit_damage(id2, P.atk_t); m.x = dx; m.z = dz; post(&m);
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

bool coop_peer(float *x, float *y, float *z, float *yaw)
{
    if (!seen) return false;
    *x = sx; *y = sy; *z = sz; *yaw = syaw;
    return true;
}
uint32_t coop_sig(void)            /* what the view must be redrawn for: the other one, to a tenth of a block */
{
    if (!seen) return 0;
    return ((uint32_t)(int)(sx * 20) * 73856093u ^ (uint32_t)(int)(sy * 20) * 19349663u ^ (uint32_t)(int)(sz * 20) * 83492791u ^ (uint32_t)(int)(syaw * 32)) | 1u;
}

int coop_ping(void) { return seen ? ping_ms : -1; }
int coop_me(void) { return port == PORT + 1 ? 2 : 1; }
#endif
