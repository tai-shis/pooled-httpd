#include <signal.h>
#include <stdio.h>
#include <unistd.h>
#include <string.h>
#include "listener.h"
#include "constants.h"
#include "pool.h"
#include "queue.h"
#include "routes.h"
#include "service_time.h"

static volatile sig_atomic_t g_stop = 0;

static void on_signal(int sig) {
    (void)sig;
    g_stop = 1;
}

/* Runs in the acceptor thread for every accepted connection. */
static void enqueue_conn(int fd, void *ctx) {
    queue *q = ctx;
    queue_item item = {
        .fd       = fd,
        .route    = ROUTE_FAST,   /* placeholder until the request is parsed */
        .priority = 0,
    };

    if (queue_try_push(q, item) != QUEUE_OK) {
        close(fd);                /* full or shutting down: drop it */
    }
}

int main(void) {
    struct sigaction sa = {.sa_handler = on_signal}; /* no SA_RESTART on purpose */
    sigemptyset(&sa.sa_mask);
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);

    int rc = 1;
    int lfd = -1;
    service_time *svc = NULL;
    queue *q = NULL;
    pool *p = NULL;

    svc = service_time_create(0.5);
    if (!svc) goto cleanup;

    q = initialize_queue(QUEUE_FIFO, 1024);
    if (!q) goto cleanup;

    p = pool_start(4, q, svc, 5000);   /* workers first, so they're ready */
    if (!p) goto cleanup;

    lfd = listener_open(8080, 128);
    if (lfd < 0) goto cleanup;

    rc = accept_loop(lfd, &g_stop, enqueue_conn, q) == 0 ? 0 : 1;

cleanup:
    if (lfd >= 0) close(lfd);
    pool_stop(p);                    /* calls shutdown_queue, joins workers */
    if (q) free_queue(q);            /* guarded: I don't know if free_queue accepts NULL */
    service_time_destroy(svc);
    return rc;
}