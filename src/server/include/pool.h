#ifndef POOL_H
#define POOL_H

#include "queue.h"
#include "service_time.h"

typedef struct pool pool;   /* opaque: thread ids and shared context live in pool.c */

/* Start `num_workers` threads. Each one loops on queue_pop until the queue
 * reports QUEUE_SHUTDOWN. Also sets SIGPIPE to SIG_IGN (process-wide).
 *
 * send_timeout_ms is applied as SO_SNDTIMEO on every client fd.
 *
 * The pool does NOT own `q` or `svc`: the caller creates them before
 * pool_start() and destroys them after pool_stop().
 *
 * Returns NULL on bad arguments or if a thread could not be created
 * (any threads already started are stopped first). */
pool *pool_start(int num_workers, queue *q, service_time *svc,
                 int send_timeout_ms);

/* Calls  shutdown_queue(q), joins every worker, then frees the pool.
 * Items still in the queue are served before workers exit.
 * Safe to call with NULL. */
void pool_stop(pool *p);

#endif
