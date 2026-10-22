/* eco_plans.h - made by build/bodies (TABLE=games/lightkeep/eco_plans.h build/bodies), not by hand: the body
 * plan each land's wild ones evolved (hal/hal_bodies.c), by home (kinds.c kind_home: cold << 4 | wet). */
#ifndef LK_ECO_PLANS_H
#define LK_ECO_PLANS_H
#define EP_DIG    1                        /* the small grazer digs (else it hops) */
#define EP_BIG    6                        /* the big grazer: */
#define EP_RUN    0                        /*   runs on open grass */
#define EP_BROWSE 2                        /*   browses */
#define EP_ROOT   4                        /*   roots */
#define EP_STALK  8                        /* the hunter stalks (else it pursues) */
static const unsigned char eco_plans[256] = {
    0, 0, 0, 0, 0, 0, 2, 10, 10, 10, 10, 12, 12, 12, 12, 12,
    0, 0, 0, 0, 0, 0, 2, 10, 10, 10, 10, 12, 12, 12, 12, 12,
    0, 0, 0, 0, 0, 0, 2, 10, 10, 10, 10, 12, 12, 12, 12, 12,
    0, 0, 0, 0, 2, 2, 2, 10, 10, 10, 10, 12, 12, 12, 12, 12,
    0, 0, 0, 0, 2, 2, 2, 10, 10, 10, 10, 12, 12, 12, 12, 12,
    0, 0, 0, 0, 2, 2, 2, 10, 10, 10, 10, 12, 12, 12, 12, 12,
    0, 0, 0, 0, 2, 2, 2, 10, 10, 10, 10, 12, 12, 12, 12, 12,
    0, 0, 0, 0, 2, 2, 2, 10, 10, 10, 10, 12, 12, 12, 12, 12,
    0, 0, 0, 0, 2, 2, 2, 10, 10, 10, 10, 12, 12, 12, 12, 12,
    0, 0, 0, 0, 2, 2, 2, 10, 10, 10, 10, 12, 12, 12, 12, 12,
    1, 1, 1, 1, 3, 3, 3, 11, 11, 11, 11, 13, 12, 12, 12, 12,
    1, 1, 1, 1, 3, 3, 3, 11, 11, 11, 11, 13, 13, 13, 12, 12,
    1, 1, 1, 1, 3, 3, 3, 11, 11, 11, 11, 13, 13, 13, 13, 12,
    1, 1, 1, 1, 3, 3, 3, 11, 11, 11, 11, 11, 13, 13, 13, 13,
    1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1,
    1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1,
};
#endif
