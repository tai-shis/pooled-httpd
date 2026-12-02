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

#define SNAPSHOT_INTERVAL_NS 100000000L
#define ACCEPTOR_THREADS 1

struct stats_thread {
    pthread_t   thread;
    stats      *server_stats; /* not owned */
    const pool *p;            /* not owned */
    atomic_bool should_stop;
};

// basically just populates the struct lol
void fill_snapshot_line(const stats_snapshot *previous, const stats_snapshot *current,
                        const snapshot_timing *timing, const char *worker_states,
                        snapshot_line *out) {
    out->elapsed_s      = (double)timing->elapsed_ns / NS_PER_S;
    out->contended      = current->lock_contended_count;
    out->uncontended    = current->lock_uncontended_count;
    out->rejected       = current->total_rejected;
    out->worker_states  = worker_states;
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

static void read_worker_states(const pool *p, char *worker_states) {
    int count = pool_get_worker_count(p);
    for (int index = 0; index < count; index++) {
        worker_states[index] = pool_get_worker_state(p, index);
    }
    worker_states[count] = '\0';
}

/* returns false once stdout can no longer be written to */
static bool print_snapshot(const snapshot_line *line) {
    char buffer[SNAPSHOT_LINE_MAX];

    if (format_snapshot_line(buffer, sizeof buffer, line) == ERROR) {
        return false;
    }
    return fputs(buffer, stdout) != EOF && fflush(stdout) != EOF;
}

static void wait_for_next_snapshot(void) {
    struct timespec interval;
    interval.tv_sec  = 0;
    interval.tv_nsec = SNAPSHOT_INTERVAL_NS;
    nanosleep(&interval, NULL);
}

static void *stats_thread_main(void *arg) {
    stats_thread   *self = arg;
    char            worker_states[MAX_THREADS + 1];
    stats_snapshot  previous = {0};
    stats_snapshot  current;
    snapshot_line   line;
    snapshot_timing timing;
    struct timespec start;
    struct timespec previous_time;
    struct timespec now;

    timing.thread_count = pool_get_worker_count(self->p) + ACCEPTOR_THREADS;

    clock_gettime(CLOCK_MONOTONIC, &start);
    previous_time = start;

    while (!atomic_load(&self->should_stop)) {
        wait_for_next_snapshot();

        clock_gettime(CLOCK_MONOTONIC, &now);
        stats_copy_snapshot(self->server_stats, &current);
        read_worker_states(self->p, worker_states);

        timing.elapsed_ns  = get_elapsed_ns(&start, &now);
        timing.interval_ns = get_elapsed_ns(&previous_time, &now);
        fill_snapshot_line(&previous, &current, &timing, worker_states, &line);

        if (!print_snapshot(&line)) {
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

stats_thread *stats_thread_start(stats *server_stats, const pool *p) {
    if (!server_stats || !p) {
        return NULL;
    }

    stats_thread *self = calloc(1, sizeof(*self));
    if (!self) {
        return NULL;
    }

    self->server_stats = server_stats;
    self->p            = p;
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
