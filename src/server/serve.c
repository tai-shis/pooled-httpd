#include "serve.h"
#include "commonlib.h"
#include "constants.h"
#include "net_io.h"
#include "routes.h"
#include "serverlib.h"

#include <errno.h>
#include <stdbool.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/socket.h>

#define REJECT_DRAIN_SIZE 512

/* recorded times for a request */
typedef struct {
    struct timespec dequeue;     /* CLOCK_MONOTONIC */
    struct timespec done;        /* CLOCK_MONOTONIC */
    struct timespec dequeue_cpu; /* CLOCK_THREAD_CPUTIME_ID, only read when stats are on */
    struct timespec done_cpu;    /* CLOCK_THREAD_CPUTIME_ID, only read when stats are on */
} request_times;

static void read_clocks(struct timespec *wall, struct timespec *cpu, bool read_cpu) {
    clock_gettime(CLOCK_MONOTONIC, wall);
    if (read_cpu) {
        clock_gettime(CLOCK_THREAD_CPUTIME_ID, cpu);
    }
}

static void set_state(const serve_probe *probe, char state) {
    if (probe && probe->state) {
        atomic_store(probe->state, state);
    }
}

static void record_request(stats *server_stats, const queue_item *item, const request_times *times,
                           int64_t prediction_error_ns) {
    if (!server_stats) {
        return;
    }

    request_sample sample = {
        .route               = item->route,
        .queue_wait_ns       = get_elapsed_ns(&item->enqueue_time, &times->dequeue),
        .service_ns          = get_elapsed_ns(&times->dequeue, &times->done),
        .cpu_service_ns      = get_elapsed_ns(&times->dequeue_cpu, &times->done_cpu),
        .end_to_end_ns       = get_elapsed_ns(&item->accept_time, &times->done),
        .prediction_error_ns = prediction_error_ns,
    };
    stats_record_request(server_stats, &sample);
}

/* |service time - tau|, read before tau takes this request into account */
static int64_t get_prediction_error_ns(service_time *service_times, route_id route,
                                       int64_t service_ns) {
    double tau_seconds = service_time_get(service_times, route);
    if (tau_seconds <= 0.0) {
        return 0; // no samples yet, so nothing was predicted
    }

    int64_t error_ns = service_ns - (int64_t)(tau_seconds * NS_PER_S);
    return error_ns < 0 ? -error_ns : error_ns;
}

/* Reads and throws away the request. The response does not depend on it yet. */
static void consume_request(int fd) {
    char   request[2048];
    size_t length = 0;

    while (length < sizeof request - 1) {
        ssize_t received = recv(fd, request + length, sizeof request - 1 - length, 0);
        if (received < 0 && errno == EINTR) {
            continue;
        }
        if (received <= 0) {
            return;
        }
        length += (size_t)received;
        request[length] = '\0';
        if (strstr(request, "\r\n\r\n")) {
            return;
        }
    }
}

int64_t serve_request(const serve_context *context, const queue_item *item, unsigned *seed,
                      const serve_probe *probe) {
    bool          measuring = context->server_stats != NULL;
    request_times times     = {0};
    read_clocks(&times.dequeue, &times.dequeue_cpu, measuring);

    if (measuring && probe && probe->serve_start_ns) {
        atomic_store(probe->serve_start_ns, timespec_to_ns(&times.dequeue));
    }

    set_send_timeout(item->fd, context->send_timeout_ms);
    set_receive_timeout(item->fd, context->receive_timeout_ms);

    const route_info *info = route_get(item->route);

    if (info) {
        set_state(probe, info->kind == ROUTE_KIND_SLEEP ? WORKER_BLOCKED : WORKER_RUNNING);
        service_route(item->route, seed);

        set_state(probe, WORKER_BLOCKED);
        consume_request(item->fd);
        send_plain_response(item->fd, 200, "OK", "ok\n");
    } else {
        set_state(probe, WORKER_BLOCKED);
        consume_request(item->fd);
        send_plain_response(item->fd, 404, "Not Found", "not found\n");
    }
    set_state(probe, WORKER_RUNNING);

    close(item->fd); /* always, even if the send failed */

    read_clocks(&times.done, &times.done_cpu, measuring);

    int64_t service_ns          = get_elapsed_ns(&times.dequeue, &times.done);
    int64_t prediction_error_ns = 0;
    if (info) {
        prediction_error_ns =
            get_prediction_error_ns(context->service_times, item->route, service_ns);
        service_time_update(context->service_times, item->route, (double)service_ns / NS_PER_S);
    }
    record_request(context->server_stats, item, &times, prediction_error_ns);

    return service_ns;
}

void reject_connection(int fd, int send_timeout_ms) {
    char junk[REJECT_DRAIN_SIZE];

    set_send_timeout(fd, send_timeout_ms);
    send_plain_response(fd, 503, "Service Unavailable", "service unavailable\n");

    // Closing with request bytes still unread makes the kernel reset the connection, and the
    // client can lose the 503. Take what has already arrived, without waiting for the rest.
    while (recv(fd, junk, sizeof junk, MSG_DONTWAIT) > 0) {
        // discard
    }
    close(fd);
}