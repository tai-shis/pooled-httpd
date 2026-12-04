#ifndef ROUTE_MIX_H
#define ROUTE_MIX_H

#include "../../common/include/routes.h"

/**
 * @brief Provides a random route ID. 
 * 
 * @param state pointer to an RNG state. The state represents the RNG
 * state for a single worker thread. Caller must ensure each thread
 * gets its own state otherwise the same sequence will occur. See
 * man rand_r(3) for more details on this. 
 * 
 * @return route_id
 */
route_id route_mix(unsigned int *state);

#endif