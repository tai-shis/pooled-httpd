#ifndef SNAPSHOT_H
#define SNAPSHOT_H

#include "config.h"

#include <stddef.h>
#include <stdint.h>

/*
 * Snapshot output on stdout. One "config" line at startup, then one block per snapshot:
 *
 * snap ...      totals, one line
 * worker ...    one line per worker
 * route ...     one line per route
 * end
 */

#define SNAPSHOT_LINE_MAX 512
#define SNAPSHOT_END_LINE "end\n"

typedef struct {
    double   elapsed_s;      /* t=, seconds since the stats thread started */
    double   requests_per_s; /* rps=, over the last interval */
    double   lock_wait_pct;  /* lockwait=, percentage of thread time blocked on the queue mutex */
    uint64_t contended;      /* contended= */
    uint64_t uncontended;    /* uncontended= */
    uint64_t rejected;       /* rejected=, 503s */
    size_t   queue_count;    /* q=, items in the queue right now */
    uint64_t requests;       /* reqs= */
    int64_t  queue_wait_ns;  /* wait_ns= */
    int64_t  service_ns;     /* svc_ns= */
    int64_t  cpu_ns;         /* cpu_ns= */
    int64_t  residence_ns;   /* res_ns= */
} snapshot_line;

typedef struct {
    int         id;           /* id= */
    char        state;        /* st=, one of the WORKER_* letters */
    uint64_t    requests;     /* reqs= */
    int64_t     busy_ns;      /* busy_ns=, dequeue to done, finished requests only */
    int64_t     cpu_ns;       /* cpu_ns=, the thread's CPU time */
    const char *route;        /* route=, path being served, or NULL when not serving ("-") */
    int64_t     since_ns;     /* since_ns=, time on the current request, 0 when not serving */
    int64_t     lock_wait_ns; /* lockwait_ns=, time blocked on the queue mutex */
    uint64_t    contended;    /* contended=, queue mutex acquisitions that had to block */
} snapshot_worker;

typedef struct {
    const char *name;          /* name=, the route's path */
    int64_t     tau_ns;        /* tau_ns=, current service time estimate */
    uint64_t    requests;      /* reqs= */
    int64_t     queue_wait_ns; /* wait_ns= */
    int64_t     service_ns;    /* svc_ns= */
    int64_t     cpu_ns;        /* cpu_ns= */
    int64_t     residence_ns;  /* res_ns= */
    int64_t     error_ns;      /* err_ns=, sum of |service time - tau| */
} snapshot_route;

/**
 * @brief Writes the config line, ending in a newline, into buffer
 *
 * @param buffer Where to write the line
 * @param size Size of buffer in bytes
 * @param server_config The active config
 * @param pid The server's process id
 * @return The line length without the NULL, or ERROR if an argument is NULL or the
 * line does not fit in buffer
 */
int format_snapshot_config(char *buffer, size_t size, const config *server_config, long pid);

/**
 * @brief Writes one snap line, ending in a newline, into buffer
 *
 * @param buffer Where to write the line
 * @param size Size of buffer in bytes
 * @param line The values to print
 * @return The line length without the NULL, or ERROR if an argument is NULL or the
 * line does not fit in buffer
 */
int format_snapshot_line(char *buffer, size_t size, const snapshot_line *line);

/**
 * @brief Writes one worker line, ending in a newline, into buffer
 *
 * @param buffer Where to write the line
 * @param size Size of buffer in bytes
 * @param worker The values to print
 * @return The line length without the NULL, or ERROR if an argument is NULL or the
 * line does not fit in buffer
 */
int format_snapshot_worker(char *buffer, size_t size, const snapshot_worker *worker);

/**
 * @brief Writes one route line, ending in a newline, into buffer
 *
 * @param buffer Where to write the line
 * @param size Size of buffer in bytes
 * @param route The values to print
 * @return The line length without the NULL, or ERROR if an argument or route->name is
 * NULL, or the line does not fit in buffer
 */
int format_snapshot_route(char *buffer, size_t size, const snapshot_route *route);

#endif
