#include "snapshot.h"
#include "constants.h"

#include <inttypes.h>
#include <stdio.h>

#define NOT_SERVING "-"

/* snprintf's result, checked so a cut-off line is an error */
static int checked_length(int length, size_t size) {
    if (length < 0 || (size_t)length >= size) {
        return ERROR;
    }
    return length;
}

static const char *get_model_name(server_model model) {
    return model == MODEL_POOL ? "pool" : "thread";
}

static const char *get_policy_name(queue_policy policy) {
    return policy == QUEUE_FIFO ? "fifo" : "priority";
}

static const char *get_full_name(full_policy full) {
    return full == FULL_BLOCK ? "block" : "reject";
}

int format_snapshot_config(char *buffer, size_t size, const config *server_config, long pid) {
    if (!buffer || !server_config) {
        return ERROR;
    }

    int length =
        snprintf(buffer, size,
                 "config pid=%ld model=%s policy=%s workers=%d capacity=%zu full=%s "
                 "alpha=%g w=%g\n",
                 pid, get_model_name(server_config->model), get_policy_name(server_config->policy),
                 server_config->num_threads, server_config->queue_capacity,
                 get_full_name(server_config->full), server_config->alpha, server_config->w);
    return checked_length(length, size);
}

int format_snapshot_line(char *buffer, size_t size, const snapshot_line *line) {
    if (!buffer || !line) {
        return ERROR;
    }

    int length =
        snprintf(buffer, size,
                 "snap t=%.1f rps=%.0f lockwait=%.1f%% contended=%" PRIu64 " uncontended=%" PRIu64
                 " rejected=%" PRIu64 " q=%zu reqs=%" PRIu64 " wait_ns=%" PRId64 " svc_ns=%" PRId64
                 " cpu_ns=%" PRId64 " res_ns=%" PRId64 "\n",
                 line->elapsed_s, line->requests_per_s, line->lock_wait_pct, line->contended,
                 line->uncontended, line->rejected, line->queue_count, line->requests,
                 line->queue_wait_ns, line->service_ns, line->cpu_ns, line->residence_ns);
    return checked_length(length, size);
}

int format_snapshot_worker(char *buffer, size_t size, const snapshot_worker *worker) {
    if (!buffer || !worker) {
        return ERROR;
    }

    int length =
        snprintf(buffer, size,
                 "worker id=%d st=%c reqs=%" PRIu64 " busy_ns=%" PRId64 " cpu_ns=%" PRId64
                 " route=%s since_ns=%" PRId64 " lockwait_ns=%" PRId64 " contended=%" PRIu64 "\n",
                 worker->id, worker->state, worker->requests, worker->busy_ns, worker->cpu_ns,
                 worker->route ? worker->route : NOT_SERVING, worker->since_ns,
                 worker->lock_wait_ns, worker->contended);
    return checked_length(length, size);
}

int format_snapshot_route(char *buffer, size_t size, const snapshot_route *route) {
    if (!buffer || !route || !route->name) {
        return ERROR;
    }

    int length =
        snprintf(buffer, size,
                 "route name=%s tau_ns=%" PRId64 " reqs=%" PRIu64 " wait_ns=%" PRId64
                 " svc_ns=%" PRId64 " cpu_ns=%" PRId64 " res_ns=%" PRId64 " err_ns=%" PRId64 "\n",
                 route->name, route->tau_ns, route->requests, route->queue_wait_ns,
                 route->service_ns, route->cpu_ns, route->residence_ns, route->error_ns);
    return checked_length(length, size);
}
