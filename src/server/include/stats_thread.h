#ifndef STATS_THREAD_H
#define STATS_THREAD_H

#include "config.h"
#include "pool.h"
#include "queue.h"
#include "routes.h"
#include "service_time.h"
#include "snapshot.h"
#include "stats.h"

#include <stdint.h>

typedef struct stats_thread stats_thread;

/* what the stats thread reads */
typedef struct {
    stats        *server_stats;
    const pool   *p; /* NULL in thread-per-request mode */
    queue        *q; /* NULL in thread-per-request mode */
    service_time *service_times;
    const config *server_config;
} stats_sources;

/* snapshot, relative to the one before it */
typedef struct {
    int64_t elapsed_ns;   /* time since the stats thread started */
    int64_t interval_ns;  /* time since the previous snapshot */
    int     thread_count; /* # of threads that take the queue mutex */
} snapshot_timing;

/**
 * @brief Fills out with the values for one snap line.
 *
 * @param previous Stats copy from the previous snapshot
 * @param current Stats copy for this snapshot
 * @param timing When this snapshot was taken
 * @param queue_count Items in the queue right now
 * @param out The line to fill
 */
void fill_snapshot_line(const stats_snapshot *previous, const stats_snapshot *current,
                        const snapshot_timing *timing, size_t queue_count, snapshot_line *out);

/**
 * @brief Fills out with the values for one worker line.
 *
 * @param id The worker's index
 * @param info The worker's counters
 * @param now_ns CLOCK_MONOTONIC time of this snapshot, in nanoseconds
 * @param out The line to fill
 */
void fill_snapshot_worker(int id, const worker_info *info, int64_t now_ns, snapshot_worker *out);

/**
 * @brief Fills out with the values for one route line.
 *
 * @param route The route
 * @param totals The route's totals from the stats copy
 * @param tau_seconds The route's current service time estimate
 * @param out The line to fill
 */
void fill_snapshot_route(route_id route, const route_totals *totals, double tau_seconds,
                         snapshot_route *out);

/**
 * @brief Starts the thread that prints the config line once, then one snapshot block to
 * stdout about every 100 ms.
 *
 * p and q may be NULL in thread-per-request mode: the block then has no worker lines and
 * always reports q=0.
 * @param sources What to read. Copied, so it can be a local.
 * @return The running thread, or NULL on bad arguments or if it could not be created
 */
stats_thread *stats_thread_start(const stats_sources *sources);

/**
 * @brief Tells the thread to stop, joins it, and frees it.
 * @param thread The thread to stop
 */
void stats_thread_stop(stats_thread *thread);

#endif
