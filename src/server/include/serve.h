#ifndef SERVE_H
#define SERVE_H

#include "queue_item.h"
#include "service_time.h"
#include "stats.h"

#include <stdatomic.h>
#include <stdint.h>

/* What serve_request needs. Nothing in it is owned, and it is only read after it is built, so
 * every thread can share one. */
typedef struct {
    service_time *service_times;
    stats        *server_stats; /* NULL when stats are off */
    int           receive_timeout_ms;
    int           send_timeout_ms;
} serve_context;

/* Optional places serve_request reports its progress, for a caller that has a worker to show.
 * Either pointer may be NULL, and a NULL probe tracks nothing. Thread-per-request passes none. */
typedef struct {
    _Atomic char    *state;          /* WORKER_* letters */
    _Atomic int64_t *serve_start_ns; /* CLOCK_MONOTONIC dequeue time, only written with stats on */
    _Atomic int     *route;          /* route_id, written once the request is read */
} serve_probe;

/**
 * @brief Reads the request on item->fd and parses it, then sets item->route and
 * item->status_code (200, 400, 404, 405, 408, or STATUS_NO_RESPONSE). item->route is
 * ROUTE_UNKNOWN unless the status is 200. Blocks for at most receive_timeout_ms per read.
 *
 * @param item The connection. item->fd stays open
 * @param receive_timeout_ms Applied as SO_RCVTIMEO before reading
 */
void read_request_route(queue_item *item, int receive_timeout_ms);

/**
 * @brief Serves one connection: reads the request unless item->status_code says it was already
 * read, runs the route if the request is valid, sends the response, closes the fd, then updates
 * tau and records the request in the stats. The pool and thread-per-request both call this, so
 * the two models do the same work for a request.
 *
 * @param context Shared settings
 * @param item The connection. item->fd is always closed before this returns
 * @param seed The calling thread's own rand_r state
 * @param probe Where to report worker state, or NULL
 * @return Wall clock time spent serving, in nanoseconds
 */
int64_t serve_request(const serve_context *context, const queue_item *item, unsigned *seed,
                      const serve_probe *probe);

/**
 * @brief Answers a connection with 503 and closes it. Called from the acceptor, so it never
 * waits on the client for longer than send_timeout_ms.
 *
 * @param fd The connection. Always closed before this returns
 * @param send_timeout_ms Applied as SO_SNDTIMEO before the response is sent
 */
void reject_connection(int fd, int send_timeout_ms);

#endif