#ifndef POOL_H
#define POOL_H

#include "queue.h"
#include "service_time.h"

typedef struct pool pool; /* opaque: thread ids and shared context live in pool.c */

/* Start `worker_count` threads. Each one loops on queue_pop until the queue
 * reports QUEUE_SHUTDOWN. Also sets SIGPIPE to SIG_IGN (process-wide).
 *
 * receive_timeout_ms and send_timeout_ms are applied as SO_RCVTIMEO and
 * SO_SNDTIMEO on every client fd.
 *
 * The pool does NOT own `q` or `service_times`: the caller creates them
 * before pool_start() and destroys them after pool_stop().
 *
 * Returns NULL on bad arguments or if a thread could not be created
 * (any threads already started are stopped first, which also shuts down `q`). */
pool *pool_start(int worker_count, queue *q, service_time *service_times, int receive_timeout_ms,
                 int send_timeout_ms);

/* Calls shutdown_queue(q), joins every worker, then frees the pool.
 * Items still in the queue are served before workers exit.
 * Safe to call with NULL. */
void pool_stop(pool *p);

#endif
