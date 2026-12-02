#include "stats_thread.h"
#include "commonlib.h"
#include "constants.h"

#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

#define SNAPSHOT_INTERVAL_NS 100000000L
#define ACCEPTOR_THREADS 1

struct stats_thread {
    pthread_t     thread;
    stats_sources sources; /* nothing in it is owned */
    atomic_bool   should_stop;
};

// basically just populates the struct lol
void fill_snapshot_line(const stats_snapshot *previous, const stats_snapshot *current,
                        const snapshot_timing *timing, size_t queue_count, snapshot_line *out) {
    out->elapsed_s      = (double)timing->elapsed_ns / NS_PER_S;
    out->contended      = current->lock_contended_count;
    out->uncontended    = current->lock_uncontended_count;
    out->rejected       = current->total_rejected;
    out->queue_count    = queue_count;
    out->requests       = current->requests;
    out->queue_wait_ns  = current->total_queue_wait_ns;
    out->service_ns     = current->total_service_ns;
    out->cpu_ns         = current->total_cpu_service_ns;
    out->residence_ns   = current->total_end_to_end_ns;
    out->requests_per_s = 0.0;
    out->lock_wait_pct  = 0.0;

    if (timing->interval_ns <= 0 || timing->thread_count <= 0) {
        return;
    }

    uint64_t new_requests     = current->requests - previous->requests;
    int64_t  new_lock_wait_ns = current->total_lock_wait_ns - previous->total_lock_wait_ns;
    double   thread_time_ns   = (double)timing->interval_ns * timing->thread_count;

    out->requests_per_s = (double)new_requests * NS_PER_S / (double)timing->interval_ns;
    out->lock_wait_pct  = (double)new_lock_wait_ns * PERCENT / thread_time_ns;
}

void fill_snapshot_worker(int id, const worker_info *info, int64_t now_ns, snapshot_worker *out) {
    const route_info *serving = route_get(info->route);

    out->id           = id;
    out->state        = info->state;
    out->requests     = info->requests;
    out->busy_ns      = info->busy_ns;
    out->cpu_ns       = info->cpu_ns;
    out->route        = serving ? serving->path : NULL;
    out->since_ns     = 0;
    out->lock_wait_ns = info->lock_wait_ns;
    out->contended    = info->contended;

    if (serving && now_ns > info->serve_start_ns) {
        out->since_ns = now_ns - info->serve_start_ns;
    }
}

void fill_snapshot_route(route_id route, const route_totals *totals, double tau_seconds,
                         snapshot_route *out) {
    const route_info *info = route_get(route);

    out->name          = info ? info->path : NULL;
    out->tau_ns        = (int64_t)(tau_seconds * NS_PER_S);
    out->requests      = totals->requests;
    out->queue_wait_ns = totals->total_queue_wait_ns;
    out->service_ns    = totals->total_service_ns;
    out->cpu_ns        = totals->total_cpu_service_ns;
    out->residence_ns  = totals->total_end_to_end_ns;
    out->error_ns      = totals->total_prediction_error_ns;
}

/* returns false once stdout can no longer be written to */
static bool print_line(const char *line, int length) {
    return length != ERROR && fputs(line, stdout) != EOF;
}

static bool print_config_line(const stats_sources *sources) {
    char buffer[SNAPSHOT_LINE_MAX];
    int  length =
        format_snapshot_config(buffer, sizeof buffer, sources->server_config, (long)getpid());
    return print_line(buffer, length) && fflush(stdout) != EOF;
}

static bool print_workers(const pool *p, int64_t now_ns) {
    char            buffer[SNAPSHOT_LINE_MAX];
    worker_info     info;
    snapshot_worker worker;

    for (int index = 0; index < pool_get_worker_count(p); index++) {
        pool_get_worker_info(p, index, &info);
        fill_snapshot_worker(index, &info, now_ns, &worker);
        if (!print_line(buffer, format_snapshot_worker(buffer, sizeof buffer, &worker))) {
            return false;
        }
    }
    return true;
}

static bool print_routes(const stats_snapshot *current, service_time *service_times) {
    char           buffer[SNAPSHOT_LINE_MAX];
    snapshot_route line;

    for (route_id route = 0; route < ROUTE_COUNT; route++) {
        double tau_seconds = service_time_get(service_times, route);
        fill_snapshot_route(route, &current->routes[route], tau_seconds, &line);
        if (!print_line(buffer, format_snapshot_route(buffer, sizeof buffer, &line))) {
            return false;
        }
    }
    return true;
}

static bool print_block(const stats_sources *sources, const stats_snapshot *previous,
                        const stats_snapshot *current, const snapshot_timing *timing,
                        int64_t now_ns) {
    char          buffer[SNAPSHOT_LINE_MAX];
    snapshot_line line;

    fill_snapshot_line(previous, current, timing, queue_get_count(sources->q), &line);

    return print_line(buffer, format_snapshot_line(buffer, sizeof buffer, &line)) &&
           print_workers(sources->p, now_ns) && print_routes(current, sources->service_times) &&
           fputs(SNAPSHOT_END_LINE, stdout) != EOF && fflush(stdout) != EOF;
}

static void wait_for_next_snapshot(void) {
    struct timespec interval;
    interval.tv_sec  = 0;
    interval.tv_nsec = SNAPSHOT_INTERVAL_NS;
    nanosleep(&interval, NULL);
}

static void *stats_thread_main(void *arg) {
    stats_thread   *self     = arg;
    stats_sources  *sources  = &self->sources;
    stats_snapshot  previous = {0};
    stats_snapshot  current;
    snapshot_timing timing;
    struct timespec start;
    struct timespec previous_time;
    struct timespec now;

    set_thread_name("stats");
    timing.thread_count = pool_get_worker_count(sources->p) + ACCEPTOR_THREADS;

    if (!print_config_line(sources)) {
        return NULL;
    }

    clock_gettime(CLOCK_MONOTONIC, &start);
    previous_time = start;

    while (!atomic_load(&self->should_stop)) {
        wait_for_next_snapshot();

        clock_gettime(CLOCK_MONOTONIC, &now);
        stats_copy_snapshot(sources->server_stats, &current);

        timing.elapsed_ns  = get_elapsed_ns(&start, &now);
        timing.interval_ns = get_elapsed_ns(&previous_time, &now);

        if (!print_block(sources, &previous, &current, &timing, timespec_to_ns(&now))) {
            return NULL;
        }
        previous      = current;
        previous_time = now;
    }
    return NULL;
}

static int create_thread_without_shutdown_signals(stats_thread *self) {
    sigset_t shutdown_signals;
    sigset_t previous_mask;

    sigemptyset(&shutdown_signals);
    sigaddset(&shutdown_signals, SIGINT);
    sigaddset(&shutdown_signals, SIGTERM);

    pthread_sigmask(SIG_BLOCK, &shutdown_signals, &previous_mask);
    int result = pthread_create(&self->thread, NULL, stats_thread_main, self);
    pthread_sigmask(SIG_SETMASK, &previous_mask, NULL);

    return result;
}

stats_thread *stats_thread_start(const stats_sources *sources) {
    if (!sources || !sources->server_stats || !sources->p || !sources->q ||
        !sources->service_times || !sources->server_config) {
        return NULL;
    }

    stats_thread *self = calloc(1, sizeof(*self));
    if (!self) {
        return NULL;
    }

    self->sources = *sources;
    atomic_init(&self->should_stop, false);

    if (create_thread_without_shutdown_signals(self) != SUCCESS) {
        free(self);
        return NULL;
    }
    return self;
}

void stats_thread_stop(stats_thread *thread) {
    if (!thread) {
        return;
    }

    atomic_store(&thread->should_stop, true);
    pthread_join(thread->thread, NULL);
    free(thread);
}
