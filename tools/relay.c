/*
 * relay.c - the meeting point for two players on different networks (src/coop.c). A game says "room CODE" once a
 * second; whatever else it sends is passed to the others of that room, unread. Nothing is kept or written down.
 *   build/relay [port]      (47010)
 */
#include <arpa/inet.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>

#define NPEER 256
#define ROOM 4                 /* a host, a friend and two who are looking */
#define GONE 30                /* seconds of silence */

static struct { struct sockaddr_in a; char code[4]; time_t at; } peer[NPEER];

int main(int argc, char **argv)
{
    int port = argc > 1 ? atoi(argv[1]) : 47010;
    int s = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in me = {0};
    me.sin_family = AF_INET; me.sin_port = htons((uint16_t)port); me.sin_addr.s_addr = htonl(INADDR_ANY);
    if (s < 0 || bind(s, (struct sockaddr *)&me, sizeof me) != 0) { perror("relay"); return 1; }
    printf("relay on UDP %d\n", port);
    fflush(stdout);
    for (;;) {
        unsigned char b[2048];
        struct sockaddr_in from;
        socklen_t fl = sizeof from;
        ssize_t n = recvfrom(s, b, sizeof b, 0, (struct sockaddr *)&from, &fl);
        if (n <= 0) continue;
        time_t now = time(NULL);
        int k = -1, gap = -1;
        for (int i = 0; i < NPEER; i++) {
            if (peer[i].at && now - peer[i].at > GONE) peer[i].at = 0;
            if (!peer[i].at) { if (gap < 0) gap = i; }
            else if (peer[i].a.sin_addr.s_addr == from.sin_addr.s_addr && peer[i].a.sin_port == from.sin_port) k = i;
        }
        if (n == 8 && !memcmp(b, "LKR1", 4)) {
            int in = 0;
            for (int i = 0; i < NPEER; i++) in += i != k && peer[i].at && !memcmp(peer[i].code, b + 4, 4);
            if (in >= ROOM) continue;
            if (k < 0) { if (gap < 0) continue; k = gap; peer[k].a = from; printf("joined room %.4s\n", (char *)b + 4); fflush(stdout); }
            memcpy(peer[k].code, b + 4, 4);
            peer[k].at = now;
            sendto(s, b, 8, 0, (struct sockaddr *)&from, sizeof from);     /* "heard you" */
            continue;
        }
        if (k < 0) continue;                                              /* a stranger: nothing is passed on */
        peer[k].at = now;
        for (int i = 0; i < NPEER; i++)
            if (i != k && peer[i].at && !memcmp(peer[i].code, peer[k].code, 4))
                sendto(s, b, (size_t)n, 0, (struct sockaddr *)&peer[i].a, sizeof peer[i].a);
    }
}
