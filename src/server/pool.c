#include "pool.h"
#include "commonlib.h"
#include "constants.h"
#include "routes.h"
#include "serve.h"
#include "serverlib.h"
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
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

static void record_worker_lock_wait(worker *self, const queue_lock_wait *lock_wait) {
    if (!lock_wait || !lock_wait->contended) {
        return;
    }
    atomic_fetch_add(&self->contended, 1);
    atomic_fetch_add(&self->lock_wait_ns, lock_wait->wait_ns);
}

static void *worker_main(void *arg) {
    worker          *self = arg;
    pool            *p    = self->p;
    unsigned         seed = (unsigned)time(NULL) ^ (unsigned)(uintptr_t)&seed;
    queue_item       item;
    queue_lock_wait  lock_wait;
    queue_lock_wait *lock_wait_out = p->server_stats ? &lock_wait : NULL;
    char             name[WORKER_NAME_MAX];

    serve_context context = {
        .service_times      = p->service_times,
        .server_stats       = p->server_stats,
        .receive_timeout_ms = p->receive_timeout_ms,
        .send_timeout_ms    = p->send_timeout_ms,
    };
    serve_probe probe = {
        .state          = &self->state,
        .serve_start_ns = p->server_stats ? &self->serve_start_ns : NULL,
        .route          = p->server_stats ? &self->route : NULL,
    };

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

        int64_t service_ns = serve_request(&context, &item, &seed, &probe);
        if (p->server_stats) {
            atomic_fetch_add(&self->busy_ns, service_ns);
            atomic_fetch_add(&self->requests, 1);
            atomic_store(&self->route, ROUTE_UNKNOWN);
        }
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
        if (pthread_create(&self->thread, NULL, worker_main, self) != SUCCESS) {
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

void pool_drain(pool *p) {
    if (!p) {
        return;
    }

    shutdown_queue(p->q); /* wake every worker blocked in pop */
    for (int i = 0; i < p->count; i++) {
        pthread_join(p->workers[i].thread, NULL);
    }
}

void pool_free(pool *p) {
    if (!p) {
        return;
    }

    free(p->workers);
    free(p);
}

void pool_stop(pool *p) {
    pool_drain(p);
    pool_free(p);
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
