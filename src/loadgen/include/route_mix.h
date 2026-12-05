#ifndef ROUTE_MIX_H
#define ROUTE_MIX_H

#include "../../common/include/routes.h"

/**
 * @brief Provides a random route ID, chosen in proportion to the weights.
 *
 * @param weights one relative weight per route, indexed by route_id.
 * A route with weight 0 is never chosen.
 * @param state pointer to an RNG state. The state represents the RNG
 * state for a single worker thread. Caller must ensure each thread
 * gets its own state otherwise the same sequence will occur. See
 * man rand_r(3) for more details on this.
 *
 * @return route_id, or ROUTE_UNKNOWN if weights or state is NULL, or
 * every weight is 0.
 */
route_id route_mix(const unsigned int weights[ROUTE_COUNT], unsigned int *state);

#endif
