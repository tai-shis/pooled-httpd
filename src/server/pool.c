#include "pool.h"
#include "net_io.h"
#include "request_log.h"
#include "routes.h"
#include "constants.h"
#include <errno.h>
#include <pthread.h>
#include <signal.h>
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
    int           receive_timeout_ms;
    int           send_timeout_ms;
};

// helper functions

static double current_seconds(void) {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return now.tv_sec + now.tv_nsec / 1e9;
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
    set_send_timeout(item.fd, p->send_timeout_ms);
    set_receive_timeout(item.fd, p->receive_timeout_ms);

    double            start = current_seconds();
    const route_info *info  = route_get(item.route);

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

    if (info) {
        service_time_update(p->service_times, item.route, current_seconds() - start);
    }
}

static void *worker_main(void *arg) {
    pool      *p    = arg;
    unsigned   seed = (unsigned)time(NULL) ^ (unsigned)(uintptr_t)&seed;
    queue_item item;

    for (;;) {
        if (queue_pop(p->q, &item) == QUEUE_SHUTDOWN) {
            return NULL; /* shut down and drained */
        }
        serve(p, item, &seed);
    }
}

pool *pool_start(int worker_count, queue *q, service_time *service_times, int receive_timeout_ms,
                 int send_timeout_ms) {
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
