#include <stdlib.h>

#include "include/route_mix.h"

route_id route_mix(const unsigned int weights[ROUTE_COUNT], unsigned int *state) {
    if (weights == NULL || state == NULL) {
        return ROUTE_UNKNOWN;
    }

    // get cumulative of weights
    unsigned int cumulative = 0;
    for (int i = 0; i < ROUTE_COUNT; i++) {
        cumulative += weights[i];
    }

    if (cumulative == 0) {
        return ROUTE_UNKNOWN;
    }

    int roll = rand_r(state) % cumulative;

    // return the first route within weight range based on roll
    unsigned int running_total = 0;
    for (int i = 0; i < ROUTE_COUNT; i++) {
        running_total += weights[i];
        if (roll < (int)running_total) {
            return (route_id)i;
        }
    }

    return ROUTE_UNKNOWN;
}
