#include "pool.h"
#include "commonlib.h"
#include "net_io.h"
#include "request_log.h"
#include "routes.h"
#include "serverlib.h"
#include "constants.h"
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/socket.h>

#define WORKER_NAME_MAX 16 /* Linux thread name limit, including the NULL */

/* Each worker writes only its own atomics. The stats thread reads them with no lock. */
typedef struct {
    pthread_t        thread;
    clockid_t        cpu_clock; /* set once in pool_start, before the stats thread starts */
    int              id;
    _Atomic char     state;
    _Atomic uint64_t requests;
    _Atomic int64_t  busy_ns;
    _Atomic int      route; /* route_id */
    _Atomic int64_t  serve_start_ns;
    _Atomic int64_t  lock_wait_ns;
    _Atomic uint64_t contended;
    struct pool     *p;
} worker;

struct pool {
    worker       *workers;
    int           count;         /* threads actually started */
    queue        *q;             /* not owned */
    service_time *service_times; /* not owned */
    stats        *server_stats;  /* not owned, NULL when stats are off */
    int           receive_timeout_ms;
    int           send_timeout_ms;
};

/* recorded times for a request */
typedef struct {
    struct timespec dequeue;     /* CLOCK_MONOTONIC */
    struct timespec done;        /* CLOCK_MONOTONIC */
    struct timespec dequeue_cpu; /* CLOCK_THREAD_CPUTIME_ID, only read when stats are on */
    struct timespec done_cpu;    /* CLOCK_THREAD_CPUTIME_ID, only read when stats are on */
} request_times;

// helper functions

static void read_clocks(struct timespec *wall, struct timespec *cpu, bool read_cpu) {
    clock_gettime(CLOCK_MONOTONIC, wall);
    if (read_cpu) {
        clock_gettime(CLOCK_THREAD_CPUTIME_ID, cpu);
    }
}

static void record_request(stats *server_stats, const queue_item *item, const request_times *times,
                           int64_t prediction_error_ns) {
    if (!server_stats) {
        return;
    }

    request_sample sample = {
        .route               = item->route,
        .queue_wait_ns       = get_elapsed_ns(&item->enqueue_time, &times->dequeue),
        .service_ns          = get_elapsed_ns(&times->dequeue, &times->done),
        .cpu_service_ns      = get_elapsed_ns(&times->dequeue_cpu, &times->done_cpu),
        .end_to_end_ns       = get_elapsed_ns(&item->accept_time, &times->done),
        .prediction_error_ns = prediction_error_ns,
    };
    stats_record_request(server_stats, &sample);
}

/* |service time - tau|, read before tau takes this request into account */
static int64_t get_prediction_error_ns(service_time *service_times, route_id route,
                                       int64_t service_ns) {
    double tau_seconds = service_time_get(service_times, route);
    if (tau_seconds <= 0.0) {
        return 0; // no samples yet, so nothing was predicted
    }

    int64_t error_ns = service_ns - (int64_t)(tau_seconds * NS_PER_S);
    return error_ns < 0 ? -error_ns : error_ns;
}

static void record_worker_lock_wait(worker *self, const queue_lock_wait *lock_wait) {
    if (!lock_wait || !lock_wait->contended) {
        return;
    }
    atomic_fetch_add(&self->contended, 1);
    atomic_fetch_add(&self->lock_wait_ns, lock_wait->wait_ns);
}

/* Read until the end of the request headers (a blank line), so the request
 * is fully consumed before we reply and close. Gives up on client close,
 * error, or receive timeout. */
static void read_request(int fd) {
    char   buffer[2048];
    size_t length = 0;

    while (length < sizeof buffer - 1) {
        ssize_t bytes_received = recv(fd, buffer + length, sizeof buffer - 1 - length, 0);
        if (bytes_received < 0 && errno == EINTR) {
            continue;
        }
        if (bytes_received <= 0) {
            return;
        }
        length += (size_t)bytes_received;
        buffer[length] = '\0';
        if (strstr(buffer, "\r\n\r\n")) {
            return;
        }
    }
}

/* Handle one request. Always closes item.fd. */
static void serve(worker *self, queue_item item, unsigned *seed) {
    pool         *p         = self->p;
    bool          measuring = p->server_stats != NULL;
    request_times times     = {0};
    read_clocks(&times.dequeue, &times.dequeue_cpu, measuring);

    if (measuring) {
        atomic_store(&self->serve_start_ns, timespec_to_ns(&times.dequeue));
        atomic_store(&self->route, item.route);
    }

    set_send_timeout(item.fd, p->send_timeout_ms);
    set_receive_timeout(item.fd, p->receive_timeout_ms);

    const route_info *info = route_get(item.route);

    if (info) {
        self->state = info->kind == ROUTE_KIND_SLEEP ? WORKER_BLOCKED : WORKER_RUNNING;
        service_route(item.route, seed);

        self->state = WORKER_BLOCKED;
        read_request(item.fd);
        send_plain_response(item.fd, 200, "OK", "ok\n");
    } else {
        self->state = WORKER_BLOCKED;
        read_request(item.fd);
        send_plain_response(item.fd, 404, "Not Found", "not found\n");
    }
    self->state = WORKER_RUNNING;

    close(item.fd); /* always, even if the send failed */

    read_clocks(&times.done, &times.done_cpu, measuring);

    int64_t service_ns          = get_elapsed_ns(&times.dequeue, &times.done);
    int64_t prediction_error_ns = 0;
    if (info) {
        prediction_error_ns = get_prediction_error_ns(p->service_times, item.route, service_ns);
        service_time_update(p->service_times, item.route, (double)service_ns / NS_PER_S);
    }
    record_request(p->server_stats, &item, &times, prediction_error_ns);

    if (measuring) {
        atomic_fetch_add(&self->busy_ns, service_ns);
        atomic_fetch_add(&self->requests, 1);
        atomic_store(&self->route, ROUTE_UNKNOWN);
    }
}

static void *worker_main(void *arg) {
    worker          *self = arg;
    pool            *p    = self->p;
    unsigned         seed = (unsigned)time(NULL) ^ (unsigned)(uintptr_t)&seed;
    queue_item       item;
    queue_lock_wait  lock_wait;
    queue_lock_wait *lock_wait_out = p->server_stats ? &lock_wait : NULL;
    char             name[WORKER_NAME_MAX];

    snprintf(name, sizeof name, "worker-%d", self->id);
    set_thread_name(name);

    for (;;) {
        self->state = WORKER_IDLE;
        if (queue_pop(p->q, &item, lock_wait_out, &self->state) == QUEUE_SHUTDOWN) {
            return NULL; /* shut down and drained */
        }
        self->state = WORKER_RUNNING;
        stats_record_lock_wait(p->server_stats, lock_wait_out);
        record_worker_lock_wait(self, lock_wait_out);
        serve(self, item, &seed);
    }
}

pool *pool_start(int worker_count, queue *q, service_time *service_times, stats *server_stats,
                 int receive_timeout_ms, int send_timeout_ms) {
    if (worker_count < 1 || !q || !service_times) {
        return NULL;
    }

    signal(SIGPIPE, SIG_IGN);

    pool *p = calloc(1, sizeof *p);
    if (!p) {
        return NULL;
    }

    p->workers = calloc((size_t)worker_count, sizeof *p->workers);
    if (!p->workers) {
        free(p);
        return NULL;
    }
    p->q                  = q;
    p->service_times      = service_times;
    p->server_stats       = server_stats;
    p->receive_timeout_ms = receive_timeout_ms;
    p->send_timeout_ms    = send_timeout_ms;

    for (int i = 0; i < worker_count; i++) {
        worker *self = &p->workers[i];
        self->p      = p;
        self->id     = i;
        self->state  = WORKER_IDLE;
        self->route  = ROUTE_UNKNOWN;
        if (pthread_create(&self->thread, NULL, worker_main, self) != 0) {
            pool_stop(p); /* stops the ones already running */
            return NULL;
        }
        p->count++;
        if (pthread_getcpuclockid(self->thread, &self->cpu_clock) != SUCCESS) {
            pool_stop(p);
            return NULL;
        }
    }
    return p;
}

void pool_stop(pool *p) {
    if (!p) {
        return;
    }

    shutdown_queue(p->q); /* wake every worker blocked in pop */
    for (int i = 0; i < p->count; i++) {
        pthread_join(p->workers[i].thread, NULL);
    }

    free(p->workers);
    free(p);
}

int pool_get_worker_count(const pool *p) {
    return p ? p->count : 0;
}

char pool_get_worker_state(const pool *p, int index) {
    return p->workers[index].state;
}

void pool_get_worker_info(const pool *p, int index, worker_info *out) {
    worker         *self = &p->workers[index];
    struct timespec cpu_time;

    out->state          = atomic_load(&self->state);
    out->requests       = atomic_load(&self->requests);
    out->busy_ns        = atomic_load(&self->busy_ns);
    out->route          = (route_id)atomic_load(&self->route);
    out->serve_start_ns = atomic_load(&self->serve_start_ns);
    out->lock_wait_ns   = atomic_load(&self->lock_wait_ns);
    out->contended      = atomic_load(&self->contended);
    out->cpu_ns         = 0;
    if (clock_gettime(self->cpu_clock, &cpu_time) == SUCCESS) {
        out->cpu_ns = timespec_to_ns(&cpu_time);
    }
}
