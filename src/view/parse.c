#include "parse.h"
#include "constants.h"

#include <ctype.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#define TO_TEXT(value) #value
#define EXPAND_TO_TEXT(value) TO_TEXT(value)
#define NAME_SCAN "%" EXPAND_TO_TEXT(NAME_TEXT_WIDTH) "s"

#define CONFIG_FIELDS 8
#define SNAP_FIELDS 12
#define WORKER_FIELDS 9
#define ROUTE_FIELDS 8

typedef struct {
    const char *word;
    line_kind   kind;
} line_prefix;

static const line_prefix prefixes[] = {
    {"config", LINE_CONFIG}, {"snap", LINE_SNAP}, {"worker", LINE_WORKER},
    {"route", LINE_ROUTE},   {"end", LINE_END},
};

static int is_word_end(char character) {
    return character == '\0' || isspace((unsigned char)character);
}

line_kind get_line_kind(const char *line) {
    if (!line) {
        return LINE_UNKNOWN;
    }

    for (size_t i = 0; i < sizeof prefixes / sizeof prefixes[0]; i++) {
        size_t length = strlen(prefixes[i].word);
        if (strncmp(line, prefixes[i].word, length) == 0 && is_word_end(line[length])) {
            return prefixes[i].kind;
        }
    }
    return LINE_UNKNOWN;
}

/* sscanf stops quietly at the first mismatch, so every field and the end of the line are checked */
static int check_scan(const char *line, int matched, int expected, int consumed) {
    if (matched != expected || consumed < 0) {
        return ERROR;
    }

    const char *rest = line + consumed;
    while (*rest != '\0') {
        if (!isspace((unsigned char)*rest)) {
            return ERROR;
        }
        rest++;
    }
    return SUCCESS;
}

int parse_config_line(const char *line, view_config *out) {
    if (!line || !out) {
        return ERROR;
    }

    int consumed = -1;
    int matched  = sscanf(line,
                          "config pid=%ld model=" NAME_SCAN " policy=" NAME_SCAN
                          " workers=%d capacity=%zu full=" NAME_SCAN " alpha=%lf w=%lf%n",
                          &out->pid, out->model, out->policy, &out->workers, &out->capacity,
                          out->full, &out->alpha, &out->w, &consumed);
    return check_scan(line, matched, CONFIG_FIELDS, consumed);
}

int parse_snap_line(const char *line, snapshot_line *out) {
    if (!line || !out) {
        return ERROR;
    }

    int consumed = -1;
    int matched =
        sscanf(line,
               "snap t=%lf rps=%lf lockwait=%lf%% contended=%" SCNu64 " uncontended=%" SCNu64
               " rejected=%" SCNu64 " q=%zu reqs=%" SCNu64 " wait_ns=%" SCNd64 " svc_ns=%" SCNd64
               " cpu_ns=%" SCNd64 " res_ns=%" SCNd64 "%n",
               &out->elapsed_s, &out->requests_per_s, &out->lock_wait_pct, &out->contended,
               &out->uncontended, &out->rejected, &out->queue_count, &out->requests,
               &out->queue_wait_ns, &out->service_ns, &out->cpu_ns, &out->residence_ns, &consumed);
    return check_scan(line, matched, SNAP_FIELDS, consumed);
}

int parse_worker_line(const char *line, view_worker *out) {
    if (!line || !out) {
        return ERROR;
    }

    int consumed = -1;
    int matched  = sscanf(
        line,
        "worker id=%d st=%c reqs=%" SCNu64 " busy_ns=%" SCNd64 " cpu_ns=%" SCNd64
        " route=" NAME_SCAN " since_ns=%" SCNd64 " lockwait_ns=%" SCNd64 " contended=%" SCNu64 "%n",
        &out->id, &out->state, &out->requests, &out->busy_ns, &out->cpu_ns, out->route,
        &out->since_ns, &out->lock_wait_ns, &out->contended, &consumed);
    return check_scan(line, matched, WORKER_FIELDS, consumed);
}

int parse_route_line(const char *line, view_route *out) {
    if (!line || !out) {
        return ERROR;
    }

    int consumed = -1;
    int matched =
        sscanf(line,
               "route name=" NAME_SCAN " tau_ns=%" SCNd64 " reqs=%" SCNu64 " wait_ns=%" SCNd64
               " svc_ns=%" SCNd64 " cpu_ns=%" SCNd64 " res_ns=%" SCNd64 " err_ns=%" SCNd64 "%n",
               out->name, &out->tau_ns, &out->requests, &out->queue_wait_ns, &out->service_ns,
               &out->cpu_ns, &out->residence_ns, &out->error_ns, &consumed);
    return check_scan(line, matched, ROUTE_FIELDS, consumed);
}
