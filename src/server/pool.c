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
    pthread_t     *threads;
    int            count;            /* threads actually started */
    queue         *q;                /* not owned */
    service_time  *svc;              /* not owned */
    int            send_timeout_ms;
};

//helper functions

static double curr_seconds(void){
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    return ts.tv_sec + ts.tv_nsec / 1e9;   
}

static void sleep_ms(long ms){
    if (ms <= 0) return;
    struct timespec req = { .tv_sec = ms / 1000, .tv_nsec = (ms % 1000) * 1000000 };
    struct timespec rem;
    while (nanosleep(&req, &rem) == -1 && errno == EINTR) {
        req = rem;
    }
}

/* Read until the end of the request headers (a blank line), so the request
 * is fully consumed before we reply and close. Gives up on client close,
 * error, or receive timeout. */
static void read_request(int fd) {
    char buf[2048];
    size_t len = 0;

    while (len < sizeof buf - 1) {
        ssize_t n = recv(fd, buf + len, sizeof buf - 1 - len, 0);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return;
        len += (size_t)n;
        buf[len] = '\0';
        if (strstr(buf, "\r\n\r\n")) return;
    }
}


static void send_response(int fd, int status, const char *body, const char *reason){
    char hdr[256];
    size_t blen = strlen(body);
    int hlen = snprintf(hdr, sizeof hdr,
        "HTTP/1.1 %d %s\r\n"
        "Content-Type: text/plain\r\n"
        "Content-Length: %zu\r\n"
        "Connection: close\r\n\r\n",
        status, reason, blen);

    if (hlen < 0 || (size_t)hlen >= sizeof hdr) return;
    if (send_all(fd, hdr, (size_t)hlen) < 0) return;   /* client left: stop */
    send_all(fd, body, blen);
}

/* Handle one request. Always closes item.fd. */
static void serve(pool *p, queue_item item, unsigned *seed) {
    set_send_timeout(item.fd, p->send_timeout_ms);
    set_recv_timeout(item.fd, p->send_timeout_ms);

    double start = curr_seconds();
    const route_info *info = route_get(item.route);

    if (info) {
        long mean   = (long)info->mean_ms;
        long jitter = mean * (long)info->jitter_pct / 100;
        long work   = mean;

        if (jitter > 0)
            work += (long)(rand_r(seed) % (2 * (unsigned long)jitter + 1))
                    - jitter;

        sleep_ms(work);

        read_request(item.fd);
        send_response(item.fd, 200, "OK", "ok\n");
    } else {
        read_request(item.fd);
        send_response(item.fd, 404, "Not Found", "not found\n");
    }

    close(item.fd);                  /* always, even if the send failed */

    if (info)
        service_time_update(p->svc, item.route, curr_seconds() - start);
}

static void *worker_main(void *arg) {
    pool *p = arg;
    unsigned seed = (unsigned)time(NULL) ^ (unsigned)(uintptr_t)&seed;
    queue_item item;

    for (;;) {
        if (queue_pop(p->q, &item) == QUEUE_SHUTDOWN)
            return NULL;             /* shut down and drained */
        serve(p, item, &seed);
    }
}


pool *pool_start(int num_workers, queue *q, service_time *svc, int send_timeout_ms) {
    if (num_workers < 1 || !q || !svc) return NULL;

    signal(SIGPIPE, SIG_IGN);

    pool *p = calloc(1, sizeof *p);
    if (!p) return NULL;

    p->threads = calloc((size_t)num_workers, sizeof *p->threads);
    if (!p->threads) {
        free(p);
        return NULL;
    }
    p->q = q;
    p->svc = svc;
    p->send_timeout_ms = send_timeout_ms;

    for (int i = 0; i < num_workers; i++) {
        if (pthread_create(&p->threads[i], NULL, worker_main, p) != 0) {
            pool_stop(p);            /* stops the ones already running */
            return NULL;
        }
        p->count++;
    }
    return p;
}

void pool_stop(pool *p) {
    if (!p) return;

    shutdown_queue(p->q);            /* wake every worker blocked in pop */
    for (int i = 0; i < p->count; i++)
        pthread_join(p->threads[i], NULL);

    free(p->threads);
    free(p);
}