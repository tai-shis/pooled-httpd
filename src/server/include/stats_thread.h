#ifndef STATS_THREAD_H
#define STATS_THREAD_H

#include "pool.h"
#include "snapshot.h"
#include "stats.h"

#include <stdint.h>

typedef struct stats_thread stats_thread;

/* snapshot, relative to the one before it */
typedef struct {
    int64_t elapsed_ns;   /* time since the stats thread started */
    int64_t interval_ns;  /* time since the previous snapshot */
    int     thread_count; /* # of threads that take the queue mutex */
} snapshot_timing;

/**
 * @brief Fills out with the values for one snapshot line.
 *
 * @param previous Stats copy from the previous snapshot
 * @param current Stats copy for this snapshot
 * @param timing When this snapshot was taken
 * @param worker_states One letter per worker, NUL-terminated, used as-is for w=
 * @param out The line to fill
 */
void fill_snapshot_line(const stats_snapshot *previous, const stats_snapshot *current,
                        const snapshot_timing *timing, const char *worker_states,
                        snapshot_line *out);

/**
 * @brief Starts the thread that prints one snapshot line to stdout about every 100 ms.
 * @param server_stats The shared stats struct. Not owned.
 * @param p The worker pool, read for worker states. Not owned.
 * @return The running thread, or NULL on bad arguments or if it could not be created
 */
stats_thread *stats_thread_start(stats *server_stats, const pool *p);

/**
 * @brief Tells the thread to stop, joins it, and frees it.
 * @param thread The thread to stop
 */
void stats_thread_stop(stats_thread *thread);

#endif
