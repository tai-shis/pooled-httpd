#ifndef POOL_H
#define POOL_H

#include "queue.h"
#include "routes.h"
#include "service_time.h"
#include "stats.h"

#include <stdint.h>

typedef struct pool pool; /* opaque: thread ids and shared context live in pool.c */

/* Start `worker_count` threads. Each one loops on queue_pop until the queue
 * reports QUEUE_SHUTDOWN. Also sets SIGPIPE to SIG_IGN (process-wide).
 *
 * receive_timeout_ms and send_timeout_ms are applied as SO_RCVTIMEO and
 * SO_SNDTIMEO on every client fd.
 *
 * Every worker records its queue lock wait and each finished request into
 * `server_stats`. Pass NULL when stats are off (--no-stats).
 *
 * The pool does NOT own `q`, `service_times`, or `server_stats`: the caller
 * creates them before pool_start() and destroys them after pool_stop().
 *
 * Returns NULL on bad arguments or if a thread could not be created
 * (any threads already started are stopped first, which also shuts down `q`). */
pool *pool_start(int worker_count, queue *q, service_time *service_times, stats *server_stats,
                 int receive_timeout_ms, int send_timeout_ms);

/* Calls shutdown_queue(q), joins every worker, then frees the pool.
 * Items still in the queue are served before workers exit.
 * Safe to call with NULL. */
void pool_stop(pool *p);

/* Number of workers running. 0 for a NULL pool. */
int pool_get_worker_count(const pool *p);

/* Current state of workers[index] */
char pool_get_worker_state(const pool *p, int index);

/* Per worker stats */
typedef struct {
    char     state;          /* WORKER_N */
    uint64_t requests;       /* # of requests finished */
    int64_t  busy_ns;        /* total time spent from dequeue -> done */
    int64_t  cpu_ns;         /* the thread's total CPU time */
    route_id route;          /* route being served, ROUTE_UNKNOWN when not serving */
    int64_t  serve_start_ns; /* CLOCK_MONOTONIC dequeue time of the current request */
    int64_t  lock_wait_ns;   /* time blocked on the queue mutex in pop */
    uint64_t contended;      /* pops that had to block on the queue mutex */
} worker_info;

/* Reads workers[index] into out. Call only between pool_start() and pool_stop(). */
void pool_get_worker_info(const pool *p, int index, worker_info *out);

#endif
