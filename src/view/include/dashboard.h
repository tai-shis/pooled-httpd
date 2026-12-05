#ifndef DASHBOARD_H
#define DASHBOARD_H

#include "constants.h"
#include "history.h"
#include "parse.h"
#include "snapshot.h"

#include <stdbool.h>

#define MAX_VIEW_ROUTES 32
#define NO_VALUE (-1.0) /* a per-interval value that needs two blocks */

/* One snapshot block: a snap line, its worker lines, and its route lines */
typedef struct {
    snapshot_line totals;
    bool          has_totals;
    bool          is_broken; /* a line in it was malformed or did not fit */
    view_worker   workers[MAX_THREADS];
    int           worker_count;
    view_route    routes[MAX_VIEW_ROUTES];
    int           route_count;
} snapshot_block;

typedef struct {
    view_config    config;
    bool           has_config;
    snapshot_block building; /* lines since the last snap line */
    snapshot_block previous; /* the complete block before latest */
    snapshot_block latest;   /* the newest complete block */
    bool           has_previous;
    bool           has_latest;
    history        requests_per_s; /* one value per complete block */
    history        queue_count;
    history        lock_wait_pct;
    history        rejected_per_s;
} dashboard;

/**
 * @brief Sets up an empty dashboard
 *
 * @param d The dashboard to set up
 */
void dashboard_initialize(dashboard *d);

/**
 * @brief Adds one snapshot line. Unknown lines are skipped. A malformed snap, worker, or
 * route line is skipped and keeps its block from being shown.
 *
 * @param d The dashboard
 * @param line The line, with or without its newline
 * @return TRUE if the screen should be redrawn (a config line, or an end line that
 * completed a block), FALSE otherwise
 */
int dashboard_handle_line(dashboard *d, const char *line);

/**
 * @brief Calculates a worker's CPU use over the last interval
 *
 * @param d The dashboard
 * @param index The worker's index in the latest block
 * @return The percentage from 0 to 100, or NO_VALUE if there is no earlier block for
 * the worker
 */
double dashboard_get_worker_cpu_pct(const dashboard *d, int index);

/**
 * @brief Calculates how much of the last interval a worker spent serving requests,
 * counting the request in progress
 *
 * @param d The dashboard
 * @param index The worker's index in the latest block
 * @return The percentage from 0 to 100, or NO_VALUE if there is no earlier block for
 * the worker
 */
double dashboard_get_worker_busy_pct(const dashboard *d, int index);

#endif
