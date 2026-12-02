#ifndef STATS_H
#define STATS_H

#include "queue.h"
#include "routes.h"

#include <stdint.h>

typedef struct stats stats;

// measured real time unless specified
typedef struct {
    route_id route;
    int64_t  queue_wait_ns;       /* time from enqueue -> dequeue */
    int64_t  service_ns;          /* time from dequeue -> done */
    int64_t  cpu_service_ns;      /* service_ns but solely on cpu time */
    int64_t  end_to_end_ns;       /* time from accept -> done */
    int64_t  prediction_error_ns; /* |service_ns - tau before this request|, 0 with no tau yet */
} request_sample;

typedef struct {
    uint64_t requests;
    int64_t  total_queue_wait_ns;
    int64_t  total_service_ns;
    int64_t  total_cpu_service_ns;
    int64_t  total_end_to_end_ns;
    int64_t  total_prediction_error_ns;
} route_totals;

typedef struct {
    route_totals routes[ROUTE_COUNT]; /* per route; requests with an invalid route are left out */
    uint64_t     requests;
    int64_t      total_queue_wait_ns;
    int64_t      total_service_ns;
    int64_t      total_cpu_service_ns;
    int64_t      total_end_to_end_ns;
    int64_t      total_lock_wait_ns;     /* total time blocked, contended acquisitions only */
    uint64_t     total_rejected;         /* number of 503s sent by the acceptor on a full queue */
    uint64_t     lock_uncontended_count; /* count of queue mutex acquired on the first try */
    uint64_t     lock_contended_count;   /* count of queue mutex acquisitions that had to block */
} stats_snapshot;

/**
 * @brief Allocates a zeroed stats struct and initializes its mutex
 * @return The new stats struct, or NULL if allocation or mutex init fails
 */
stats *initialize_stats(void);

/**
 * @brief Destroys the mutex and frees the struct. Call only after every thread
 * that records into it has been joined. Safe to call with NULL.
 * @param s The stats struct to free
 */
void free_stats(stats *s);

/**
 * @brief Worker: adds one finished request. Does nothing if s or sample is NULL.
 * @param s The shared stats struct
 * @param sample The request's measurements
 */
void stats_record_request(stats *s, const request_sample *sample);

/**
 * @brief Acceptor or worker: adds one queue mutex acquisition, counted as
 * contended or uncontended. Does nothing if s or lock_wait is NULL.
 * @param s The shared stats struct
 * @param lock_wait The lock wait filled in by queue_push/queue_try_push/queue_pop
 */
void stats_record_lock_wait(stats *s, const queue_lock_wait *lock_wait);

/**
 * @brief Acceptor: counts one 503 sent because the queue was full (--full reject).
 * Does nothing if s is NULL.
 * @param s The shared stats struct
 */
void stats_record_rejection(stats *s);

/**
 * @brief Copies every counter into out under the stats mutex, so the copy is
 * consistent. Zeroes out if s is NULL. Does nothing if out is NULL.
 * @param s The shared stats struct
 * @param out Where to write the copy
 */
void stats_copy_snapshot(stats *s, stats_snapshot *out);

#endif /* STATS_H */
