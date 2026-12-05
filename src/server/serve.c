#include "serve.h"
#include "commonlib.h"
#include "constants.h"
#include "http_io.h"
#include "net_io.h"
#include "request_parse.h"
#include "routes.h"
#include "serverlib.h"

#include <stdbool.h>
#include <time.h>
#include <unistd.h>
#include <sys/socket.h>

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

static int get_read_failure_status_code(read_status status) {
    switch (status) {
    case READ_TIMEOUT:
        return HTTP_REQUEST_TIMEOUT;
    case READ_TOO_LONG:
        return HTTP_BAD_REQUEST;
    default:
        return STATUS_NO_RESPONSE; // READ_CLOSED or READ_ERROR: the client is gone
    }
}

static int get_parse_status_code(request_status status) {
    switch (status) {
    case REQ_OK:
        return HTTP_OK;
    case REQ_NOT_FOUND:
        return HTTP_NOT_FOUND;
    case REQ_NOT_ALLOWED:
        return HTTP_METHOD_NOT_ALLOWED;
    default:
        return HTTP_BAD_REQUEST;
    }
}

void read_request_route(queue_item *item, int receive_timeout_ms) {
    char request[REQUEST_BUFFER_SIZE];

    item->route = ROUTE_UNKNOWN;
    set_receive_timeout(item->fd, receive_timeout_ms);

    read_status read_result = read_request(item->fd, request, sizeof request);
    if (read_result != READ_OK) {
        item->status_code = get_read_failure_status_code(read_result);
        return;
    }

    route_id       route        = ROUTE_UNKNOWN;
    request_status parse_result = request_parse(request, &route);
    item->status_code           = get_parse_status_code(parse_result);
    if (parse_result == REQ_OK) {
        item->route = route;
    }
}

static void send_status_response(int fd, int status_code) {
    switch (status_code) {
    case HTTP_OK:
        send_plain_response(fd, HTTP_OK, "OK", "ok\n");
        return;
    case HTTP_BAD_REQUEST:
        send_plain_response(fd, HTTP_BAD_REQUEST, "Bad Request", "bad request\n");
        return;
    case HTTP_NOT_FOUND:
        send_plain_response(fd, HTTP_NOT_FOUND, "Not Found", "not found\n");
        return;
    case HTTP_METHOD_NOT_ALLOWED:
        send_plain_response(fd, HTTP_METHOD_NOT_ALLOWED, "Method Not Allowed",
                            "method not allowed\n");
        return;
    case HTTP_REQUEST_TIMEOUT:
        send_plain_response(fd, HTTP_REQUEST_TIMEOUT, "Request Timeout", "request timeout\n");
        return;
    default:
        return; // STATUS_NO_RESPONSE: there is no client left to answer
    }
}

/* Closing with request bytes still unread makes the kernel reset the connection, and the client
 * can lose the response. Discard what has already arrived, without waiting for the rest, then 
 * close. */
static void close_connection(int fd) {
    char unread[UNREAD_DRAIN_SIZE];
    while (recv(fd, unread, sizeof unread, MSG_DONTWAIT) > 0) {
        // discard
    }
    close(fd);
}

static void set_route(const serve_probe *probe, route_id route) {
    if (probe && probe->route) {
        atomic_store(probe->route, route);
    }
}

static void run_route(route_id route, unsigned *seed, const serve_probe *probe) {
    const route_info *info = route_get(route);
    set_state(probe, info->kind == ROUTE_KIND_SLEEP ? WORKER_BLOCKED : WORKER_RUNNING);
    service_route(route, seed);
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

    queue_item request = *item;
    if (request.status_code == STATUS_NOT_READ) {
        set_state(probe, WORKER_BLOCKED);
        read_request_route(&request, context->receive_timeout_ms);
    }
    set_route(probe, request.route);

    bool is_valid_request = request.status_code == HTTP_OK;
    if (is_valid_request) {
        run_route(request.route, seed, probe);
    }

    set_state(probe, WORKER_BLOCKED);
    send_status_response(request.fd, request.status_code);
    set_state(probe, WORKER_RUNNING);

    close_connection(request.fd); /* always, even if the send failed */

    read_clocks(&times.done, &times.done_cpu, measuring);

    int64_t service_ns          = get_elapsed_ns(&times.dequeue, &times.done);
    int64_t prediction_error_ns = 0;
    if (is_valid_request) {
        prediction_error_ns =
            get_prediction_error_ns(context->service_times, request.route, service_ns);
        service_time_update(context->service_times, request.route, (double)service_ns / NS_PER_S);
    }
    record_request(context->server_stats, &request, &times, prediction_error_ns);

    return service_ns;
}

void reject_connection(int fd, int send_timeout_ms) {
    set_send_timeout(fd, send_timeout_ms);
    send_plain_response(fd, 503, "Service Unavailable", "service unavailable\n");
    close_connection(fd);
}