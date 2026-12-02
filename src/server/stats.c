#include "stats.h"
#include "constants.h"

#include <stdlib.h>
#include <pthread.h>

struct stats {
    pthread_mutex_t lock;   /* protects the snapshot */
    stats_snapshot  totals; /* cumulative totals, updated under lock */
};

stats *initialize_stats(void) {
    stats *s = calloc(1, sizeof(*s));

    if (!s) {
        return NULL;
    }

    if (pthread_mutex_init(&s->lock, NULL) != SUCCESS) {
        free(s);
        return NULL;
    }

    return s;
}

void free_stats(stats *s) {
    if (!s) {
        return;
    }

    pthread_mutex_destroy(&s->lock);
    free(s);
}

void stats_record_request(stats *s, const request_sample *sample) {
    if (!s || !sample) {
        return;
    }

    pthread_mutex_lock(&s->lock);

    s->totals.requests++;
    s->totals.total_queue_wait_ns += sample->queue_wait_ns;
    s->totals.total_service_ns += sample->service_ns;
    s->totals.total_cpu_service_ns += sample->cpu_service_ns;
    s->totals.total_end_to_end_ns += sample->end_to_end_ns;

    if (sample->route >= 0 && sample->route < ROUTE_COUNT) {
        route_totals *route = &s->totals.routes[sample->route];
        route->requests++;
        route->total_queue_wait_ns += sample->queue_wait_ns;
        route->total_service_ns += sample->service_ns;
        route->total_cpu_service_ns += sample->cpu_service_ns;
        route->total_end_to_end_ns += sample->end_to_end_ns;
        route->total_prediction_error_ns += sample->prediction_error_ns;
    }

    pthread_mutex_unlock(&s->lock);
}

void stats_record_lock_wait(stats *s, const queue_lock_wait *lock_wait) {
    if (!s || !lock_wait) {
        return;
    }

    pthread_mutex_lock(&s->lock);

    if (lock_wait->contended) {
        s->totals.lock_contended_count++;
        s->totals.total_lock_wait_ns += lock_wait->wait_ns;
    } else {
        s->totals.lock_uncontended_count++;
    }

    pthread_mutex_unlock(&s->lock);
}

void stats_record_rejection(stats *s) {
    if (!s) {
        return;
    }

    pthread_mutex_lock(&s->lock);
    s->totals.total_rejected++;
    pthread_mutex_unlock(&s->lock);
}

void stats_copy_snapshot(stats *s, stats_snapshot *out) {
    if (!out) {
        return;
    }

    // not recording stats, zero out snapshot
    if (!s) {
        *out = (stats_snapshot){0};
        return;
    }

    pthread_mutex_lock(&s->lock);
    *out = s->totals;
    pthread_mutex_unlock(&s->lock);
}