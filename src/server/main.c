#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>
#include "config.h"
#include "constants.h"
#include "errprint.h"
#include "full_policy.h"
#include "listener.h"
#include "net_io.h"
#include "pool.h"
#include "queue.h"
#include "routes.h"
#include "service_time.h"
#include "stats.h"
#include "stats_thread.h"

#define LISTEN_BACKLOG 128

static volatile sig_atomic_t g_stop = 0;

typedef struct {
    queue        *q;
    service_time *service_times;
    stats        *server_stats; /* NULL when stats are off */
    full_policy   full;
    double        w;
    int           send_timeout_ms;
} acceptor_context;

static void on_signal(int signal_number) {
    (void)signal_number;
    g_stop = 1;
}

/* w * tau[route] in nanoseconds. Only the priority queue reads it. */
static int64_t get_cost_ns(const acceptor_context *acceptor, route_id route) {
    double tau_seconds = service_time_get(acceptor->service_times, route);
    return (int64_t)(acceptor->w * tau_seconds * NS_PER_S);
}

static queue_status push_connection(const acceptor_context *acceptor, queue_item item,
                                    queue_lock_wait *lock_wait) {
    if (acceptor->full == FULL_REJECT) {
        return queue_try_push(acceptor->q, item, lock_wait);
    }
    return queue_push(acceptor->q, item, lock_wait);
}

static void reject_connection(int fd, int send_timeout_ms) {
    set_send_timeout(fd, send_timeout_ms);
    send_plain_response(fd, 503, "Service Unavailable", "service unavailable\n");
    close(fd);
}

/* Runs in the acceptor thread for every accepted connection. */
static void enqueue_connection(int fd, void *ctx) {
    const acceptor_context *acceptor = ctx;
    route_id                route    = ROUTE_FAST; /* placeholder until the request is parsed */
    queue_item              item     = {
                         .fd      = fd,
                         .route   = route,
                         .cost_ns = get_cost_ns(acceptor, route),
    };
    clock_gettime(CLOCK_MONOTONIC, &item.accept_time);

    queue_lock_wait  lock_wait;
    queue_lock_wait *lock_wait_out = acceptor->server_stats ? &lock_wait : NULL;

    queue_status status = push_connection(acceptor, item, lock_wait_out);
    if (status == QUEUE_OK) {
        stats_record_lock_wait(acceptor->server_stats, lock_wait_out);
        return;
    }
    if (status == QUEUE_FULL) {
        stats_record_rejection(acceptor->server_stats);
        reject_connection(fd, acceptor->send_timeout_ms);
        return;
    }
    close(fd); /* shutting down */
}

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IOLBF, 0); /* a pipe is fully buffered by default */

    struct sigaction signal_action = {.sa_handler = on_signal}; /* no SA_RESTART on purpose */
    sigemptyset(&signal_action.sa_mask);
    sigaction(SIGINT, &signal_action, NULL);
    sigaction(SIGTERM, &signal_action, NULL);

    config server_config;
    int    config_status = config_parse(&server_config, argc, argv);
    if (config_status != SUCCESS) {
        printerr(config_status);
        return 1;
    }

    int              exit_code     = 1;
    int              listen_fd     = -1;
    service_time    *service_times = NULL;
    stats           *server_stats  = NULL;
    queue           *q             = NULL;
    pool            *p             = NULL;
    stats_thread    *snapshots     = NULL;
    acceptor_context acceptor      = {0};

    service_times = service_time_create(server_config.alpha);
    if (!service_times) {
        goto cleanup;
    }

    if (server_config.stats_enabled) {
        server_stats = initialize_stats();
        if (!server_stats) {
            goto cleanup;
        }
    }

    q = initialize_queue(server_config.policy, server_config.queue_capacity);
    if (!q) {
        goto cleanup;
    }

    /* workers first, so they're ready */
    p = pool_start(server_config.num_threads, q, service_times, server_stats,
                   server_config.rcv_timeout_ms, server_config.snd_timeout_ms);
    if (!p) {
        goto cleanup;
    }

    if (server_stats) {
        stats_sources sources = {
            .server_stats  = server_stats,
            .p             = p,
            .q             = q,
            .service_times = service_times,
            .server_config = &server_config,
        };
        snapshots = stats_thread_start(&sources);
        if (!snapshots) {
            goto cleanup;
        }
    }

    listen_fd = listener_open(server_config.port, LISTEN_BACKLOG);
    if (listen_fd < 0) {
        goto cleanup;
    }

    acceptor = (acceptor_context){
        .q               = q,
        .service_times   = service_times,
        .server_stats    = server_stats,
        .full            = server_config.full,
        .w               = server_config.w,
        .send_timeout_ms = server_config.snd_timeout_ms,
    };
    exit_code = accept_loop(listen_fd, &g_stop, enqueue_connection, &acceptor) == 0 ? 0 : 1;

cleanup:
    if (listen_fd >= 0) {
        close(listen_fd);
    }
    stats_thread_stop(snapshots); /* before pool_stop: it reads worker states */
    pool_stop(p);                 /* calls shutdown_queue, joins workers */
    free_queue(q);                /* NULL q guarded in free_queue */
    service_time_destroy(service_times);
    free_stats(server_stats); /* after pool_stop: no worker can still record */
    return exit_code;
}
