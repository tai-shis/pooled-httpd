#include <stdlib.h>

#include "include/route_mix.h"

/**
 * Route     Share     CPU Time (from functionality doc)
 * /fast     38.5%     ~1ms
 * /slow     15.4%     ~50ms
 * /bimodal  23.1%     ~10.9ms
 * /api      23.1%     ~20ms
 */
static const unsigned int WEIGHTS[ROUTE_COUNT] = {[ROUTE_FAST]    = 50, // values 0-49
                                                  [ROUTE_SLOW]    = 20, // values 50-69
                                                  [ROUTE_BIMODAL] = 30, // values 70-99
                                                  [ROUTE_API]     = 30, // values 100-129
                                                  [ROUTE_DB]      = 0};

route_id route_mix(unsigned int *state) {
    // get cumulative of weights
    unsigned int cumulative = 0;
    for (int i = 0; i < ROUTE_COUNT; i++) {
        cumulative += WEIGHTS[i];
    }

    int roll = rand_r(state) % cumulative;

    // return the first route within weight range based on roll
    unsigned int running_total = 0;
    for (int i = 0; i < ROUTE_COUNT; i++) {
        running_total += WEIGHTS[i];
        if (roll < (int)running_total) {
            return (route_id)i;
        }
    }

    return ROUTE_UNKNOWN;
}