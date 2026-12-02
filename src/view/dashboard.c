#include "dashboard.h"

#include <string.h>

static void reset_block(snapshot_block *block) {
    memset(block, 0, sizeof *block);
}

void dashboard_initialize(dashboard *d) {
    memset(d, 0, sizeof *d);
}

/* thread-per-request mode prints no worker lines */
static int get_expected_worker_count(const dashboard *d, int found) {
    if (!d->has_config) {
        return found;
    }
    return strcmp(d->config.model, "pool") == 0 ? d->config.workers : 0;
}

static bool is_block_complete(const dashboard *d, const snapshot_block *block) {
    return block->has_totals && !block->is_broken &&
           block->worker_count == get_expected_worker_count(d, block->worker_count);
}

static int handle_config(dashboard *d, const char *line) {
    d->has_config   = parse_config_line(line, &d->config) == SUCCESS;
    d->has_previous = false;
    d->has_latest   = false;
    reset_block(&d->building);
    history_clear(&d->requests_per_s);
    history_clear(&d->queue_count);
    history_clear(&d->lock_wait_pct);
    history_clear(&d->rejected_per_s);
    return TRUE;
}

static int handle_snap(dashboard *d, const char *line) {
    reset_block(&d->building);
    d->building.has_totals = parse_snap_line(line, &d->building.totals) == SUCCESS;
    d->building.is_broken  = !d->building.has_totals;
    return FALSE;
}

static int handle_worker(dashboard *d, const char *line) {
    snapshot_block *block = &d->building;

    if (block->worker_count >= MAX_THREADS ||
        parse_worker_line(line, &block->workers[block->worker_count]) == ERROR) {
        block->is_broken = true;
        return FALSE;
    }
    block->worker_count++;
    return FALSE;
}

static int handle_route(dashboard *d, const char *line) {
    snapshot_block *block = &d->building;

    if (block->route_count >= MAX_VIEW_ROUTES ||
        parse_route_line(line, &block->routes[block->route_count]) == ERROR) {
        block->is_broken = true;
        return FALSE;
    }
    block->route_count++;
    return FALSE;
}

static double get_interval_ns(const dashboard *d) {
    return (d->latest.totals.elapsed_s - d->previous.totals.elapsed_s) * NS_PER_S;
}

static double get_rejected_per_s(const dashboard *d) {
    double interval_ns = get_interval_ns(d);

    if (!d->has_previous || interval_ns <= 0.0) {
        return 0.0;
    }
    uint64_t new_rejected = d->latest.totals.rejected - d->previous.totals.rejected;
    return (double)new_rejected * NS_PER_S / interval_ns;
}

static void add_history_samples(dashboard *d) {
    const snapshot_line *totals = &d->latest.totals;

    history_add(&d->requests_per_s, totals->requests_per_s);
    history_add(&d->queue_count, (double)totals->queue_count);
    history_add(&d->lock_wait_pct, totals->lock_wait_pct);
    history_add(&d->rejected_per_s, get_rejected_per_s(d));
}

static int handle_end(dashboard *d) {
    int is_ready = FALSE;

    if (is_block_complete(d, &d->building)) {
        d->previous     = d->latest;
        d->has_previous = d->has_latest;
        d->latest       = d->building;
        d->has_latest   = true;
        add_history_samples(d);
        is_ready = TRUE;
    }
    reset_block(&d->building);
    return is_ready;
}

int dashboard_handle_line(dashboard *d, const char *line) {
    if (!d || !line) {
        return FALSE;
    }

    switch (get_line_kind(line)) {
    case LINE_CONFIG:
        return handle_config(d, line);
    case LINE_SNAP:
        return handle_snap(d, line);
    case LINE_WORKER:
        return handle_worker(d, line);
    case LINE_ROUTE:
        return handle_route(d, line);
    case LINE_END:
        return handle_end(d);
    default:
        return FALSE;
    }
}

/* the same worker in the block before latest, or NULL if there is none */
static const view_worker *find_previous_worker(const dashboard *d, int index) {
    if (!d->has_previous || index >= d->previous.worker_count) {
        return NULL;
    }

    const view_worker *worker = &d->previous.workers[index];
    return worker->id == d->latest.workers[index].id ? worker : NULL;
}

/* t= has one decimal, so the interval is approximate and a share can land past 100 */
static double to_clamped_pct(int64_t part_ns, double interval_ns) {
    double pct = (double)part_ns * PERCENT / interval_ns;

    if (pct < 0.0) {
        return 0.0;
    }
    return pct > PERCENT ? PERCENT : pct;
}

double dashboard_get_worker_cpu_pct(const dashboard *d, int index) {
    if (!d || !d->has_latest || index < 0 || index >= d->latest.worker_count) {
        return NO_VALUE;
    }

    const view_worker *before      = find_previous_worker(d, index);
    double             interval_ns = get_interval_ns(d);
    if (!before || interval_ns <= 0.0) {
        return NO_VALUE;
    }
    return to_clamped_pct(d->latest.workers[index].cpu_ns - before->cpu_ns, interval_ns);
}

/* busy_ns only grows when a request finishes, so the time on the current one is added */
static int64_t get_serving_ns(const view_worker *worker) {
    return worker->busy_ns + worker->since_ns;
}

double dashboard_get_worker_busy_pct(const dashboard *d, int index) {
    if (!d || !d->has_latest || index < 0 || index >= d->latest.worker_count) {
        return NO_VALUE;
    }

    const view_worker *before      = find_previous_worker(d, index);
    double             interval_ns = get_interval_ns(d);
    if (!before || interval_ns <= 0.0) {
        return NO_VALUE;
    }
    return to_clamped_pct(get_serving_ns(&d->latest.workers[index]) - get_serving_ns(before),
                          interval_ns);
}
