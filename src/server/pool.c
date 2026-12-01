#include "pool.h"
#include "commonlib.h"
#include "net_io.h"
#include "request_log.h"
#include "routes.h"
#include "constants.h"
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/socket.h>

struct pool {
    pthread_t    *threads;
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

static void record_request(stats *server_stats, const queue_item *item,
                           const request_times *times) {
    if (!server_stats) {
        return;
    }

    request_sample sample = {
        .queue_wait_ns  = get_elapsed_ns(&item->enqueue_time, &times->dequeue),
        .service_ns     = get_elapsed_ns(&times->dequeue, &times->done),
        .cpu_service_ns = get_elapsed_ns(&times->dequeue_cpu, &times->done_cpu),
        .end_to_end_ns  = get_elapsed_ns(&item->accept_time, &times->done),
    };
    stats_record_request(server_stats, &sample);
}

static void sleep_ms(long ms) {
    if (ms <= 0) {
        return;
    }
    struct timespec requested = {.tv_sec = ms / 1000, .tv_nsec = (ms % 1000) * 1000000};
    struct timespec remaining;
    while (nanosleep(&requested, &remaining) == -1 && errno == EINTR) {
        requested = remaining;
    }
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
static void serve(pool *p, queue_item item, unsigned *seed) {
    bool          measuring = p->server_stats != NULL;
    request_times times     = {0};
    read_clocks(&times.dequeue, &times.dequeue_cpu, measuring);

    set_send_timeout(item.fd, p->send_timeout_ms);
    set_receive_timeout(item.fd, p->receive_timeout_ms);

    const route_info *info = route_get(item.route);

    if (info) {
        long mean   = (long)info->mean_ms;
        long jitter = mean * (long)info->jitter_pct / 100;
        long work   = mean;

        if (jitter > 0) {
            work += (long)(rand_r(seed) % (2 * (unsigned long)jitter + 1)) - jitter;
        }

        sleep_ms(work);

        read_request(item.fd);
        send_response(item.fd, 200, "OK", "ok\n");
    } else {
        read_request(item.fd);
        send_response(item.fd, 404, "Not Found", "not found\n");
    }

    close(item.fd); /* always, even if the send failed */

    read_clocks(&times.done, &times.done_cpu, measuring);

    if (info) {
        int64_t service_ns = get_elapsed_ns(&times.dequeue, &times.done);
        service_time_update(p->service_times, item.route, (double)service_ns / NS_PER_S);
    }
    record_request(p->server_stats, &item, &times);
}

static void *worker_main(void *arg) {
    pool            *p    = arg;
    unsigned         seed = (unsigned)time(NULL) ^ (unsigned)(uintptr_t)&seed;
    queue_item       item;
    queue_lock_wait  lock_wait;
    queue_lock_wait *lock_wait_out = p->server_stats ? &lock_wait : NULL;

    for (;;) {
        if (queue_pop(p->q, &item, lock_wait_out) == QUEUE_SHUTDOWN) {
            return NULL; /* shut down and drained */
        }
        stats_record_lock_wait(p->server_stats, lock_wait_out);
        serve(p, item, &seed);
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

    p->threads = calloc((size_t)worker_count, sizeof *p->threads);
    if (!p->threads) {
        free(p);
        return NULL;
    }
    p->q                  = q;
    p->service_times      = service_times;
    p->server_stats       = server_stats;
    p->receive_timeout_ms = receive_timeout_ms;
    p->send_timeout_ms    = send_timeout_ms;

    for (int i = 0; i < worker_count; i++) {
        if (pthread_create(&p->threads[i], NULL, worker_main, p) != 0) {
            pool_stop(p); /* stops the ones already running */
            return NULL;
        }
        p->count++;
    }
    return p;
}

void pool_stop(pool *p) {
    if (!p) {
        return;
    }

    shutdown_queue(p->q); /* wake every worker blocked in pop */
    for (int i = 0; i < p->count; i++) {
        pthread_join(p->threads[i], NULL);
    }

    free(p->threads);
    free(p);
}
