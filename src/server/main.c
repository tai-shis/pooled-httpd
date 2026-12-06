#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>
#include <sys/resource.h>
#include "config.h"
#include "constants.h"
#include "errprint.h"
#include "full_policy.h"
#include "listener.h"
#include "net_io.h"
#include "pool.h"
#include "queue.h"
#include "routes.h"
#include "serve.h"
#include "service_time.h"
#include "stats.h"
#include "stats_thread.h"
#include "tpr.h"
#include "signals.h"

#define LISTEN_BACKLOG 128

typedef struct {
    queue        *q;       /* NULL in thread-per-request mode */
    tpr          *threads; /* NULL in pool mode */
    service_time *service_times;
    stats        *server_stats; /* NULL when stats are off */
    full_policy   full;
    queue_policy  policy;
    double        w;
    int           receive_timeout_ms;
    int           send_timeout_ms;
} acceptor_context;

/* w * tau[route] in nanoseconds. Only the priority queue reads it. */
static int64_t get_cost_ns(const acceptor_context *acceptor, route_id route) {
    double tau_seconds = service_time_get(acceptor->service_times, route);
    return (int64_t)(acceptor->w * tau_seconds * NS_PER_S);
}

static void reject_accepted_connection(const acceptor_context *acceptor, int fd) {
    stats_record_rejection(acceptor->server_stats);
    reject_connection(fd, acceptor->send_timeout_ms);
}

static queue_status push_connection(const acceptor_context *acceptor, queue_item item,
                                    queue_lock_wait *lock_wait) {
    if (acceptor->full == FULL_REJECT) {
        return queue_try_push(acceptor->q, item, lock_wait);
    }
    return queue_push(acceptor->q, item, lock_wait);
}

/* Pool model: the acceptor hands the connection to a worker through the queue. The priority
 * queue orders by route, so in priority mode the acceptor reads the request first. A slow client
 * delays other accepts by up to the receive timeout. */
static void enqueue_connection(const acceptor_context *acceptor, int fd) {
    queue_item item = {.fd = fd, .route = ROUTE_UNKNOWN, .status_code = STATUS_NOT_READ};
    clock_gettime(CLOCK_MONOTONIC, &item.accept_time);

    if (acceptor->policy == QUEUE_PRIORITY) {
        read_request_route(&item, acceptor->receive_timeout_ms);
    }
    item.cost_ns = get_cost_ns(acceptor, item.route); /* 0 for ROUTE_UNKNOWN */

    queue_lock_wait  lock_wait;
    queue_lock_wait *lock_wait_out = acceptor->server_stats ? &lock_wait : NULL;

    queue_status status = push_connection(acceptor, item, lock_wait_out);
    if (status == QUEUE_OK) {
        stats_record_lock_wait(acceptor->server_stats, lock_wait_out);
        return;
    }
    if (status == QUEUE_FULL) {
        reject_accepted_connection(acceptor, fd);
        return;
    }
    close(fd); /* shutting down */
}

/* Thread-per-request model: the acceptor starts a detached thread for the connection. */
static void spawn_connection(const acceptor_context *acceptor, int fd) {
    if (tpr_dispatch(acceptor->threads, fd) == TPR_FAILED) {
        /* No thread could be created, for example at the process's thread limit (EAGAIN) */
        reject_accepted_connection(acceptor, fd);
    }
}

/* Runs in the acceptor thread for every accepted connection. */
static void handle_connection(int fd, void *ctx) {
    const acceptor_context *acceptor = ctx;
    if (acceptor->threads) {
        spawn_connection(acceptor, fd);
    } else {
        enqueue_connection(acceptor, fd);
    }
}

/* Prints r_usage  */
static void print_rusage() {
    struct rusage usage;
    int           ru_status = getrusage(RUSAGE_SELF, &usage);
    if (ru_status == ERROR) {
        return;
    }

    fprintf(stderr, "Voluntary Context Switches: %ld\n", usage.ru_nvcsw);
    fprintf(stderr, "Involuntary Context Switches: %ld\n", usage.ru_nivcsw);
}

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IOLBF, 0); /* a pipe is fully buffered by default */

    config server_config;
    int    config_status = config_parse(&server_config, argc, argv);

    if (config_status != SUCCESS) {
        printerr(config_status);
        return 1;
    }

    if (install_signals() == ERROR) {
        return 1;
    }

    int              exit_code     = 1;
    int              listen_fd     = -1;
    service_time    *service_times = NULL;
    stats           *server_stats  = NULL;
    queue           *q             = NULL;
    pool            *p             = NULL;
    tpr             *threads       = NULL;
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

    serve_context serve = {
        .service_times      = service_times,
        .server_stats       = server_stats,
        .receive_timeout_ms = server_config.rcv_timeout_ms,
        .send_timeout_ms    = server_config.snd_timeout_ms,
    };

    if (server_config.model == MODEL_THREAD_PER_REQUEST) {
        /* One thread per connection: there is no queue to fill and no pool to start */
        threads = tpr_start(&serve);
        if (!threads) {
            goto cleanup;
        }
    } else {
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
    }

    if (server_stats) {
        stats_sources sources = {
            .server_stats  = server_stats,
            .p             = p, /* NULL in thread-per-request mode: no worker lines */
            .q             = q, /* NULL in thread-per-request mode: q=0 */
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
        .q                  = q,
        .threads            = threads,
        .service_times      = service_times,
        .server_stats       = server_stats,
        .full               = server_config.full,
        .policy             = server_config.policy,
        .w                  = server_config.w,
        .receive_timeout_ms = server_config.rcv_timeout_ms,
        .send_timeout_ms    = server_config.snd_timeout_ms,
    };
    exit_code = accept_loop(listen_fd, signals_stop_flag(), signals_wake_fd(), handle_connection,
                            &acceptor) == 0
                    ? 0
                    : 1;

cleanup:
    if (listen_fd >= 0) {
        close(listen_fd);
    }
    pool_drain(p);                /* calls shutdown_queue, serves what is queued, joins workers */
    tpr_stop(threads);            /* waits until no request thread is still recording */
    stats_thread_stop(snapshots); /* after the drain, so its last block counts every request */
    pool_free(p);                 /* after stats_thread_stop: it reads worker states */
    free_queue(q);                /* NULL q guarded in free_queue */
    service_time_destroy(service_times);
    free_stats(server_stats); /* after pool_drain: no worker can still record */
    signals_close();
    print_rusage();
    return exit_code;
}
