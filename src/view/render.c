#include "render.h"
#include "constants.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#define QUEUE_BAR_WIDTH 30
#define QUEUE_BAR_FILLED "█"
#define QUEUE_BAR_EMPTY "░"
#define QUEUE_BAR_TEXT_MAX (QUEUE_BAR_WIDTH * 3 + 1) /* each block character is 3 bytes */
#define VALUE_TEXT_MAX 32
#define CELL_TEXT_MAX (NAME_TEXT_MAX + 32) /* a name plus its color codes */
#define NOT_SHOWN "-"
#define SEPARATOR " · "

#define LOAD_WARN_PCT 50.0 /* worker CPU, worker busy, and queue fill */
#define LOAD_HIGH_PCT 80.0
#define LOCK_WAIT_WARN_PCT 5.0
#define LOCK_WAIT_HIGH_PCT 20.0

/* workers box bottom, plus routes box top, column names, "all" row, and bottom */
#define ROWS_AFTER_WORKERS 5

#define GRAPH_LABEL_COLUMNS 10
#define GRAPH_VALUE_COLUMNS 28 /* "  now " and "  max ", each with an 8-wide value */

#define WORKER_COLUMNS COLOR_BOLD "%4s  %2s  %8s  %6s  %6s  %-10s  %9s  %11s  %9s"
#define WORKER_ROW "%4d  %s  %8" PRIu64 "  %s  %s  %s  %s  %11.1f  %9" PRIu64
#define ROUTE_COLUMNS COLOR_BOLD "%-10s  %8s  %9s  %9s  %9s  %9s  %9s  %9s"
#define ROUTE_ROW "%s  %8" PRIu64 "  %s  %s  %s  %s  %s  %s"
#define STATE_WIDTH 2
#define PCT_WIDTH 6
#define ROUTE_NAME_WIDTH (-10) /* left aligned */
#define SINCE_WIDTH 9
#define AVERAGE_WIDTH 9

/* one history graph: its label, color, values, and how to print a value */
typedef struct {
    const char    *label;
    const char    *color;
    const history *values;
    double         scale; /* the value drawn as a full block, or 0 for the largest shown */
    const char    *number_format;
} graph_row;

typedef struct {
    int running;
    int idle;
    int blocked;
    int lock;
} state_counts;

static double to_ms(int64_t ns) {
    return (double)ns / NS_PER_MS;
}

static const char *get_level_color(double value, double warn, double high) {
    if (value >= high) {
        return COLOR_RED;
    }
    return value >= warn ? COLOR_YELLOW : COLOR_GREEN;
}

static const char *get_state_color(char state) {
    switch (state) {
    case WORKER_RUNNING:
        return COLOR_GREEN;
    case WORKER_BLOCKED:
        return COLOR_YELLOW;
    case WORKER_LOCK:
        return COLOR_RED;
    default:
        return COLOR_DIM;
    }
}

/* text padded to width (negative is left aligned), in color, with "-" always dimmed */
static void make_cell(char *out, size_t size, const char *color, const char *text, int width) {
    if (strcmp(text, NOT_SHOWN) == 0) {
        color = COLOR_DIM;
    }
    snprintf(out, size, "%s%*s" COLOR_RESET, color, width, text);
}

static void make_pct_cell(char *out, size_t size, double pct) {
    char text[VALUE_TEXT_MAX];

    if (pct == NO_VALUE) {
        make_cell(out, size, COLOR_DIM, NOT_SHOWN, PCT_WIDTH);
        return;
    }
    snprintf(text, sizeof text, "%.1f", pct);
    make_cell(out, size, get_level_color(pct, LOAD_WARN_PCT, LOAD_HIGH_PCT), text, PCT_WIDTH);
}

static void make_average_cell(char *out, size_t size, int64_t total_ns, uint64_t count) {
    char text[VALUE_TEXT_MAX];

    snprintf(text, sizeof text, NOT_SHOWN);
    if (count > 0) {
        snprintf(text, sizeof text, "%.2f", to_ms(total_ns) / (double)count);
    }
    make_cell(out, size, NO_COLOR, text, AVERAGE_WIDTH);
}

static bool is_thread_model(const dashboard *d) {
    return d->has_config && strcmp(d->config.model, "thread") == 0;
}

static void render_summary_top(const dashboard *d, screen *s) {
    const view_config *c = &d->config;

    if (!d->has_config) {
        screen_add_box_top(s, COLOR_CYAN "pooled-httpd" COLOR_RESET SEPARATOR
                                         "waiting for the config line");
        return;
    }
    screen_add_box_top(
        s,
        COLOR_CYAN "pooled-httpd" COLOR_RESET SEPARATOR "pid %ld" SEPARATOR "%s" SEPARATOR
                   "%s" SEPARATOR "full %s" SEPARATOR "%d workers" SEPARATOR
                   "capacity %zu" SEPARATOR "alpha %g" SEPARATOR "w %g",
        c->pid, c->model, c->policy, c->full, c->workers, c->capacity, c->alpha, c->w);
}

static void render_totals(const snapshot_line *totals, screen *s) {
    const char *rejected_color = totals->rejected > 0 ? COLOR_RED : NO_COLOR;
    const char *lock_color =
        get_level_color(totals->lock_wait_pct, LOCK_WAIT_WARN_PCT, LOCK_WAIT_HIGH_PCT);

    screen_add_box_line(s,
                        "t %.1fs   " COLOR_BOLD "rps %.0f" COLOR_RESET "   reqs %" PRIu64
                        "   %s503s %" PRIu64 COLOR_RESET "   %slock wait %.1f%%" COLOR_RESET
                        "   contended %" PRIu64 "   uncontended %" PRIu64,
                        totals->elapsed_s, totals->requests_per_s, totals->requests, rejected_color,
                        totals->rejected, lock_color, totals->lock_wait_pct, totals->contended,
                        totals->uncontended);
}

static void fill_queue_bar(char *bar, size_t size, size_t count, size_t capacity) {
    size_t filled = capacity > 0 ? count * QUEUE_BAR_WIDTH / capacity : 0;

    if (filled > QUEUE_BAR_WIDTH) {
        filled = QUEUE_BAR_WIDTH;
    }
    bar[0] = '\0';
    for (size_t i = 0; i < QUEUE_BAR_WIDTH; i++) {
        strncat(bar, i < filled ? QUEUE_BAR_FILLED : QUEUE_BAR_EMPTY, size - strlen(bar) - 1);
    }
}

static void render_queue(const dashboard *d, screen *s) {
    char   bar[QUEUE_BAR_TEXT_MAX];
    size_t count = d->latest.totals.queue_count;

    if (!d->has_config || d->config.capacity == 0) {
        screen_add_box_line(s, "queue  %zu", count);
        return;
    }

    double fill_pct = (double)count * PERCENT / (double)d->config.capacity;
    fill_queue_bar(bar, sizeof bar, count, d->config.capacity);
    screen_add_box_line(s, "queue  %s%s" COLOR_RESET "  %zu / %zu",
                        get_level_color(fill_pct, LOAD_WARN_PCT, LOAD_HIGH_PCT), bar, count,
                        d->config.capacity);
}

static int get_graph_width(const screen *s) {
    size_t box_width = screen_get_box_width(s);

    if (box_width <= GRAPH_LABEL_COLUMNS + GRAPH_VALUE_COLUMNS) {
        return 0;
    }
    size_t width = box_width - GRAPH_LABEL_COLUMNS - GRAPH_VALUE_COLUMNS;
    return width < HISTORY_MAX ? (int)width : HISTORY_MAX;
}

static void render_graph(screen *s, const graph_row *row) {
    char   graph[GRAPH_TEXT_MAX];
    char   now[VALUE_TEXT_MAX];
    char   max[VALUE_TEXT_MAX];
    int    width     = get_graph_width(s);
    double max_value = history_get_max(row->values, width);
    double scale     = row->scale > 0.0 ? row->scale : max_value;

    history_format_graph(row->values, width, scale, graph, sizeof graph);
    snprintf(now, sizeof now, row->number_format, history_get(row->values, 0));
    snprintf(max, sizeof max, row->number_format, max_value);
    screen_add_box_line(s, "%-*s%s%s" COLOR_RESET "  now %8s  max %8s", GRAPH_LABEL_COLUMNS,
                        row->label, row->color, graph, now, max);
}

static double get_lock_wait_scale(const history *lock_wait_pct, int width) {
    double max_value = history_get_max(lock_wait_pct, width);
    return max_value > LOCK_WAIT_WARN_PCT ? max_value : LOCK_WAIT_WARN_PCT;
}

static void render_graphs(const dashboard *d, screen *s) {
    const snapshot_line *totals   = &d->latest.totals;
    double               capacity = d->has_config ? (double)d->config.capacity : 0.0;
    double               fill_pct = capacity > 0.0 ? totals->queue_count * PERCENT / capacity : 0.0;
    const char          *lock_color =
        get_level_color(totals->lock_wait_pct, LOCK_WAIT_WARN_PCT, LOCK_WAIT_HIGH_PCT);

    graph_row rows[] = {
        {"rps", COLOR_CYAN, &d->requests_per_s, 0.0, "%.0f"},
        {"queue", get_level_color(fill_pct, LOAD_WARN_PCT, LOAD_HIGH_PCT), &d->queue_count,
         capacity, "%.0f"},
        {"lock wait", lock_color, &d->lock_wait_pct,
         get_lock_wait_scale(&d->lock_wait_pct, get_graph_width(s)), "%.1f%%"},
        {"503/s", COLOR_RED, &d->rejected_per_s, 0.0, "%.0f"},
    };

    for (size_t i = 0; i < sizeof rows / sizeof rows[0]; i++) {
        render_graph(s, &rows[i]);
    }
}

static void count_state(state_counts *counts, char state) {
    switch (state) {
    case WORKER_RUNNING:
        counts->running++;
        break;
    case WORKER_IDLE:
        counts->idle++;
        break;
    case WORKER_BLOCKED:
        counts->blocked++;
        break;
    case WORKER_LOCK:
        counts->lock++;
        break;
    default:
        break;
    }
}

static void render_workers_top(const snapshot_block *block, screen *s) {
    state_counts counts = {0};

    for (int i = 0; i < block->worker_count; i++) {
        count_state(&counts, block->workers[i].state);
    }
    screen_add_box_top(
        s,
        "workers %d" SEPARATOR COLOR_GREEN "%d running" COLOR_RESET SEPARATOR COLOR_DIM
        "%d idle" COLOR_RESET SEPARATOR COLOR_YELLOW "%d blocked" COLOR_RESET SEPARATOR COLOR_RED
        "%d lock" COLOR_RESET,
        block->worker_count, counts.running, counts.idle, counts.blocked, counts.lock);
}

static void render_worker_row(const dashboard *d, int index, screen *s) {
    const view_worker *worker       = &d->latest.workers[index];
    char               state_text[] = {worker->state, '\0'};
    char               since_text[VALUE_TEXT_MAX];
    char               state[CELL_TEXT_MAX];
    char               cpu[CELL_TEXT_MAX];
    char               busy[CELL_TEXT_MAX];
    char               route[CELL_TEXT_MAX];
    char               since[CELL_TEXT_MAX];

    snprintf(since_text, sizeof since_text, "%.1f", to_ms(worker->since_ns));
    if (strcmp(worker->route, NOT_SHOWN) == 0) {
        snprintf(since_text, sizeof since_text, NOT_SHOWN);
    }

    make_cell(state, sizeof state, get_state_color(worker->state), state_text, STATE_WIDTH);
    make_pct_cell(cpu, sizeof cpu, dashboard_get_worker_cpu_pct(d, index));
    make_pct_cell(busy, sizeof busy, dashboard_get_worker_busy_pct(d, index));
    make_cell(route, sizeof route, COLOR_CYAN, worker->route, ROUTE_NAME_WIDTH);
    make_cell(since, sizeof since, NO_COLOR, since_text, SINCE_WIDTH);

    screen_add_box_line(s, WORKER_ROW, worker->id, state, worker->requests, cpu, busy, route, since,
                        to_ms(worker->lock_wait_ns), worker->contended);
}

/* rows_kept is how many rows to leave free below the worker rows */
static int get_worker_rows(const snapshot_block *block, const screen *s, int rows_kept) {
    int rows = screen_get_rows_left(s) - rows_kept;

    if (rows <= 0) {
        return 0;
    }
    return block->worker_count <= rows ? block->worker_count : rows - 1;
}

static void render_worker_table(const dashboard *d, screen *s) {
    const snapshot_block *block = &d->latest;

    screen_add_box_line(s, WORKER_COLUMNS, "id", "st", "reqs", "cpu%", "busy%", "route", "since ms",
                        "lockwait ms", "contended");

    int shown = get_worker_rows(block, s, block->route_count + ROWS_AFTER_WORKERS);
    for (int i = 0; i < shown; i++) {
        render_worker_row(d, i, s);
    }
    if (shown < block->worker_count) {
        screen_add_box_line(s, COLOR_DIM "+%d more", block->worker_count - shown);
    }
}

static void render_workers(const dashboard *d, screen *s) {
    if (is_thread_model(d)) {
        screen_add_box_top(s, "workers" SEPARATOR "one thread per request");
        screen_add_box_bottom(s);
        return;
    }

    render_workers_top(&d->latest, s);
    render_worker_table(d, s);
    screen_add_box_bottom(s);
}

static void render_route_row(const view_route *route, screen *s) {
    char tau_text[VALUE_TEXT_MAX];
    char name[CELL_TEXT_MAX];
    char tau[CELL_TEXT_MAX];
    char wait[CELL_TEXT_MAX];
    char service[CELL_TEXT_MAX];
    char cpu[CELL_TEXT_MAX];
    char residence[CELL_TEXT_MAX];
    char error[CELL_TEXT_MAX];

    snprintf(tau_text, sizeof tau_text, "%.2f", to_ms(route->tau_ns));
    make_cell(name, sizeof name, COLOR_CYAN, route->name, ROUTE_NAME_WIDTH);
    make_cell(tau, sizeof tau, NO_COLOR, tau_text, AVERAGE_WIDTH);
    make_average_cell(wait, sizeof wait, route->queue_wait_ns, route->requests);
    make_average_cell(service, sizeof service, route->service_ns, route->requests);
    make_average_cell(cpu, sizeof cpu, route->cpu_ns, route->requests);
    make_average_cell(residence, sizeof residence, route->residence_ns, route->requests);
    make_average_cell(error, sizeof error, route->error_ns, route->requests);

    screen_add_box_line(s, ROUTE_ROW, name, route->requests, tau, wait, service, cpu, residence,
                        error);
}

/* the totals have no tau or error, since those are per route */
static void render_all_routes_row(const snapshot_line *totals, screen *s) {
    char name[CELL_TEXT_MAX];
    char not_shown[CELL_TEXT_MAX];
    char wait[CELL_TEXT_MAX];
    char service[CELL_TEXT_MAX];
    char cpu[CELL_TEXT_MAX];
    char residence[CELL_TEXT_MAX];

    make_cell(name, sizeof name, COLOR_BOLD, "all", ROUTE_NAME_WIDTH);
    make_cell(not_shown, sizeof not_shown, COLOR_DIM, NOT_SHOWN, AVERAGE_WIDTH);
    make_average_cell(wait, sizeof wait, totals->queue_wait_ns, totals->requests);
    make_average_cell(service, sizeof service, totals->service_ns, totals->requests);
    make_average_cell(cpu, sizeof cpu, totals->cpu_ns, totals->requests);
    make_average_cell(residence, sizeof residence, totals->residence_ns, totals->requests);

    screen_add_box_line(s, ROUTE_ROW, name, totals->requests, not_shown, wait, service, cpu,
                        residence, not_shown);
}

static void render_routes(const snapshot_block *block, screen *s) {
    screen_add_box_top(s, "routes" SEPARATOR COLOR_DIM
                          "ms, tau is the current estimate, the rest are averages since start");
    screen_add_box_line(s, ROUTE_COLUMNS, "route", "reqs", "tau", "wait", "service", "cpu",
                        "residence", "error");
    for (int i = 0; i < block->route_count; i++) {
        render_route_row(&block->routes[i], s);
    }
    render_all_routes_row(&block->totals, s);
    screen_add_box_bottom(s);
}

void render_dashboard(const dashboard *d, screen *s) {
    render_summary_top(d, s);

    if (!d->has_latest) {
        screen_add_box_line(s, COLOR_DIM "waiting for the first snapshot...");
        screen_add_box_bottom(s);
        return;
    }

    render_totals(&d->latest.totals, s);
    render_queue(d, s);
    render_graphs(d, s);
    screen_add_box_bottom(s);
    render_workers(d, s);
    render_routes(&d->latest, s);
}
