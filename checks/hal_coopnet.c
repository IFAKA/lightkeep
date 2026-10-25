/*
 * hal_coopnet.c - the Mac's cable for KYAN co-op (games/kyan/coop.h): one TCP connection, non-blocking, on this computer or the network.
 *   build/sdl-kyan --host [ADDR]    listen (default 127.0.0.1:47474)
 *   build/sdl-kyan --join [ADDR]    connect (default 127.0.0.1:47474); ADDR is HOST, HOST:PORT or :PORT
 *   --ready                         press READY by itself once both are in the lobby (scripted runs)
 * The game never blocks here: send/recv return at once, and the accept / connect is tried again on each call until it works.
 * A closed connection reads as no data; the lockstep then times out and the match stops with LINK LOST (coop.c).
 */
#define _POSIX_C_SOURCE 200112L
#define _DARWIN_C_SOURCE
#define _DEFAULT_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
#include "../games/kyan/coop.h"

#define DEF_PORT "47474"
static int req_mode, req_ready;                 /* from the command line: 1 host, 2 join */
static char req_addr[96];
static char name[128];
static int lfd = -1, cfd = -1, pending = -1;    /* the listener; the connection; a connect in progress */
static int is_host, tries;
static struct sockaddr_storage peer; static socklen_t peer_len;

void coop_net_request(int mode, const char *addr, int ready)
{
    req_mode = mode; req_ready = ready;
    snprintf(req_addr, sizeof req_addr, "%s", addr ? addr : "");
}
void hal_cmdline(int argc, char **argv)
{
    for (int i = 1; i < argc; i++) {
        int m = !strcmp(argv[i], "--host") ? 1 : !strcmp(argv[i], "--join") ? 2 : 0;
        if (m) coop_net_request(m, i + 1 < argc && strncmp(argv[i + 1], "--", 2) ? argv[i + 1] : "", req_ready);
        else if (!strcmp(argv[i], "--ready")) req_ready = 1;
    }
}
int coop_plat_cmdline(void) { return req_mode ? req_mode | (req_ready ? 4 : 0) : 0; }
const char *coop_plat_name(void) { return name; }

static void nonblock(int fd)
{
    int fl = fcntl(fd, F_GETFL, 0);
    fcntl(fd, F_SETFL, fl | O_NONBLOCK);
    int one = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
#ifdef SO_NOSIGPIPE
    setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
}
static void drop_conn(void) { if (cfd >= 0) close(cfd); cfd = -1; }

void coop_plat_close(void)
{
    drop_conn();
    if (pending >= 0) close(pending);
    if (lfd >= 0) close(lfd);
    lfd = pending = -1; name[0] = 0;
}

static int resolve(const char *addr, int passive)
{
    char host[96] = "127.0.0.1", port[16] = DEF_PORT;
    if (addr && addr[0]) {
        const char *c = strrchr(addr, ':');
        if (c) { if (c > addr) snprintf(host, sizeof host, "%.*s", (int)(c - addr), addr); if (c[1]) snprintf(port, sizeof port, "%s", c + 1); }
        else if (addr[0] >= '0' && addr[0] <= '9' && !strchr(addr, '.')) snprintf(port, sizeof port, "%s", addr);
        else snprintf(host, sizeof host, "%s", addr);
    }
    struct addrinfo hints, *res = NULL;
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_INET; hints.ai_socktype = SOCK_STREAM; hints.ai_flags = passive ? AI_PASSIVE : 0;
    if (getaddrinfo(host, port, &hints, &res) || !res) return -1;
    memcpy(&peer, res->ai_addr, res->ai_addrlen); peer_len = (socklen_t)res->ai_addrlen;
    freeaddrinfo(res);
    snprintf(name, sizeof name, "%s:%s", host, port);
    return 0;
}

int coop_plat_open(int host, const char *addr)
{
    coop_plat_close();
    is_host = host; tries = 0;
    if (!addr || !addr[0]) addr = req_addr;
    if (resolve(addr, host) < 0) return -1;
    if (host) {
        lfd = socket(AF_INET, SOCK_STREAM, 0);
        if (lfd < 0) return -1;
        int one = 1;
        setsockopt(lfd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
        if (bind(lfd, (struct sockaddr *)&peer, peer_len) < 0 || listen(lfd, 1) < 0) { close(lfd); lfd = -1; return -1; }
        nonblock(lfd);
    }
    return 0;
}

static void try_connect(void)
{
    if (pending < 0) {
        if (tries++ % 10) return;                         /* a new attempt every ~10 calls (a third of a second) */
        pending = socket(AF_INET, SOCK_STREAM, 0);
        if (pending < 0) return;
        nonblock(pending);
        if (connect(pending, (struct sockaddr *)&peer, peer_len) == 0) { cfd = pending; pending = -1; return; }
        if (errno != EINPROGRESS) { close(pending); pending = -1; }
        return;
    }
    struct pollfd p = { pending, POLLOUT, 0 };
    if (poll(&p, 1, 0) <= 0) return;
    int e = 0; socklen_t el = sizeof e;
    getsockopt(pending, SOL_SOCKET, SO_ERROR, &e, &el);
    if (e) { close(pending); pending = -1; return; }
    cfd = pending; pending = -1;
}
static void try_accept(void)
{
    int fd = accept(lfd, NULL, NULL);
    if (fd < 0) return;
    nonblock(fd);
    cfd = fd;
}

static int net_send(void *ctx, const uint8_t *b, int n)
{
    (void)ctx;
    if (cfd < 0) return n;                                  /* nobody there: the bytes are lost, the next packet repairs it */
    int w = (int)send(cfd, b, (size_t)n, 0);
    if (w < 0) { if (errno != EAGAIN && errno != EWOULDBLOCK) drop_conn(); return n; }
    return w;
}
static int net_recv(void *ctx, uint8_t *b, int max)
{
    (void)ctx;
    if (cfd < 0) { if (is_host) { if (lfd >= 0) try_accept(); } else try_connect(); }
    if (cfd < 0) return 0;
    int r = (int)recv(cfd, b, (size_t)max, 0);
    if (r > 0) return r;
    if (r == 0 || (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) drop_conn();   /* the other side closed */
    return 0;
}
coop_link_t coop_plat_link(void) { return (coop_link_t){ net_send, net_recv, NULL }; }
