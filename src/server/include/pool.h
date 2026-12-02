#ifndef POOL_H
#define POOL_H

#include "queue.h"
#include "service_time.h"
#include "stats.h"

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

#endif
