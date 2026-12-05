#ifndef WORKERS_H
#define WORKERS_H

#include <time.h>
#include "../../common/include/request_log.h"

typedef struct {
    int successes;
    int failures;
    int srvc_unavailable;
} worker_results;

typedef struct {
    unsigned int        seed_state;
    struct timespec     deadline;
    struct timespec     cutoff;
    const char         *host;
    int                 port; // port fd
    request_log         rq_log;
    int                 worker_idx;
    worker_results      results;
    int                 rcv_timeout_ms;
    int                 snd_timeout_ms;
    const unsigned int *route_weights; // one weight per route_id, shared by all workers
} worker_data;

/**
 * @brief Worker thread function that sends, and logs results of
 * requests sent to the server by threads. The, worker_data info,
 * route, and latency are all logged in a logfile.
 *
 * @param arg pointer to struct for thread arguments.See workers.h for
 * information on what this struct should hold.
 */
void *worker_run(void *arg);

#endif