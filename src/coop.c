/*
 * coop.c - a first two-player link (LK_COOP builds only): both start the same world, send where they are and each
 * block they change over svc_net (UDP), and draw the other one. A try, not finished: a lost packet is not sent again,
 * a change far from the other player is dropped, and mobs, items, chests and the clock are not shared.
 */
#include "lightkeep.h"
#ifdef LK_COOP
#include "svc_net.h"
uint32_t hal_time_us(void);
#include "kit.h"
#include <stdio.h>

#define PORT 47000                 /* and PORT + 1: two copies on one computer */
enum { M_POS = 1, M_BLOCK };
typedef struct { uint32_t magic, id; int32_t type, b; float x, y, z, yaw; uint32_t sent, echo, held, tod, day; } msg_t;
static uint32_t got_us, got_at;    /* the other's last send time, and when it came: echoed back for their ping */
static int ping_ms = -1;
#define MAGIC 0x4C4B4331u          /* "LKC1" */

static uint32_t id;
static int port, quiet, seen;      /* quiet: applying the other's block, do not send it back; seen: frames the peer stays drawn */
static msg_t peer;

static void post(msg_t *m)
{
    m->magic = MAGIC; m->id = id;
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
    static uint32_t n;
    if (!port) {                   /* join, then take the first free port */
        if (!n++) svc_net_join();
        if (svc_net_status() != NET_UP) return;
        port = svc_net_open(PORT) ? PORT : svc_net_open(PORT + 1) ? PORT + 1 : 0;
        if (!port) return;
        id = svc_net_ip() * 31u + (uint32_t)port;
    }
    svc_net_poll();
    msg_t m;
    while (svc_net_recv(&m, sizeof m, NULL, NULL) == (int)sizeof m) {
        if (m.magic != MAGIC || m.id == id) continue;
        if (m.type == M_POS) {
            uint32_t now = hal_time_us();
            peer = m; seen = 3 * TARGET_FPS; got_us = m.sent; got_at = now;
            if (m.echo) { int ms = (int)((now - m.echo - m.held) / 1000u); ping_ms = ping_ms < 0 ? ms : (ping_ms * 3 + ms) / 4; }
            if (in_world && port != PORT && (M.day != m.day || (M.tod > m.tod ? M.tod - m.tod : m.tod - M.tod) > TARGET_FPS)) { M.day = m.day; M.tod = m.tod; }   /* one clock: the first one's */
        }
        else if (in_world) { quiet = 1; set_block((int)m.x, (int)m.y, (int)m.z, m.b); quiet = 0; }
    }
    if (seen) seen--;
    if (in_world && n++ % 3 == 0) {
        msg_t me = {0};
        me.type = M_POS; me.x = P.x; me.y = P.y; me.z = P.z; me.yaw = P.yaw;
        me.tod = M.tod; me.day = M.day;
        me.sent = hal_time_us() | 1u; me.echo = got_us; me.held = me.sent - got_at;
        post(&me);
    }
}

bool coop_peer(float *x, float *y, float *z, float *yaw)
{
    if (!seen) return false;
    *x = peer.x; *y = peer.y; *z = peer.z; *yaw = peer.yaw;
    return true;
}
uint32_t coop_sig(void)            /* what the view must be redrawn for: the other one, to a tenth of a block */
{
    if (!seen) return 0;
    return ((uint32_t)(int)(peer.x * 10) * 73856093u ^ (uint32_t)(int)(peer.y * 10) * 19349663u ^ (uint32_t)(int)(peer.z * 10) * 83492791u ^ (uint32_t)(int)(peer.yaw * 16)) | 1u;
}

rect_t coop_rect(void) { return (rect_t){SCREEN_W - 98, 2, 96, KIT_LINE + 6}; }
int coop_ping(void) { return seen ? ping_ms : -1; }

void coop_hud(uint16_t *fb)
{
    char l[24];
    rect_t r = coop_rect();
    if (coop_ping() < 0) snprintf(l, sizeof l, "NO PLAYER");
    else snprintf(l, sizeof l, "PING %d MS", ping_ms);
    kit_label(fb, r.x, r.y, r.w, r.h);
    kit_text_clip(fb, r.x + 6, r.y + 3, r.w - 12, l, K_TEXT);
}
#endif
