#include "unity.h"
#include "stats_thread.h"

#include <string.h>

/* 9 workers plus the acceptor */
#define KNOWN_THREAD_COUNT 10
#define KNOWN_INTERVAL_NS 100000000L
#define KNOWN_ELAPSED_NS 12300000000L
#define KNOWN_QUEUE_COUNT 17
#define KNOWN_NOW_NS 5000000000L

static char buffer[SNAPSHOT_LINE_MAX];

void setUp(void) {
    memset(buffer, 0, sizeof buffer);
}

void tearDown(void) {
}

static snapshot_timing make_known_timing(void) {
    snapshot_timing timing = {
        .elapsed_ns   = KNOWN_ELAPSED_NS,
        .interval_ns  = KNOWN_INTERVAL_NS,
        .thread_count = KNOWN_THREAD_COUNT,
    };
    return timing;
}

static worker_info make_serving_worker(void) {
    worker_info info = {
        .state          = 'B',
        .requests       = 40,
        .busy_ns        = 7000,
        .cpu_ns         = 3000,
        .route          = ROUTE_API,
        .serve_start_ns = KNOWN_NOW_NS - 12000000,
        .lock_wait_ns   = 900,
        .contended      = 2,
    };
    return info;
}

static void print_line(const stats_snapshot *previous, const stats_snapshot *current,
                       const snapshot_timing *timing) {
    snapshot_line line;
    fill_snapshot_line(previous, current, timing, KNOWN_QUEUE_COUNT, &line);
    TEST_ASSERT_NOT_EQUAL(-1, format_snapshot_line(buffer, sizeof buffer, &line));
}

/* 84 requests and 31 ms of lock wait across 10 threads in 100 ms: 840 rps, 3.1% */
void test_known_stats_give_expected_line(void) {
    stats_snapshot  previous = {.requests               = 1000,
                                .total_lock_wait_ns     = 5000000,
                                .lock_contended_count   = 100,
                                .lock_uncontended_count = 9000,
                                .total_rejected         = 1};
    stats_snapshot  current  = {.requests               = 1084,
                                .total_queue_wait_ns    = 400,
                                .total_service_ns       = 500,
                                .total_cpu_service_ns   = 450,
                                .total_end_to_end_ns    = 950,
                                .total_lock_wait_ns     = 36000000,
                                .lock_contended_count   = 120,
                                .lock_uncontended_count = 9400,
                                .total_rejected         = 2};
    snapshot_timing timing   = make_known_timing();

    print_line(&previous, &current, &timing);

    TEST_ASSERT_EQUAL_STRING("snap t=12.3 rps=840 lockwait=3.1% contended=120 uncontended=9400 "
                             "rejected=2 q=17 reqs=1084 wait_ns=400 svc_ns=500 cpu_ns=450 "
                             "res_ns=950\n",
                             buffer);
}

void test_no_change_gives_zero_rates(void) {
    stats_snapshot  totals = {.requests = 500, .total_lock_wait_ns = 7000000};
    snapshot_timing timing = make_known_timing();

    print_line(&totals, &totals, &timing);

    TEST_ASSERT_NOT_NULL(strstr(buffer, " rps=0 lockwait=0.0% "));
}

void test_zero_interval_gives_zero_rates(void) {
    stats_snapshot  previous = {0};
    stats_snapshot  current  = {.requests = 50, .total_lock_wait_ns = 1000000};
    snapshot_timing timing   = make_known_timing();
    timing.interval_ns       = 0;

    print_line(&previous, &current, &timing);

    TEST_ASSERT_NOT_NULL(strstr(buffer, " rps=0 lockwait=0.0% "));
}

void test_serving_worker_gives_route_and_time_on_it(void) {
    worker_info     info = make_serving_worker();
    snapshot_worker worker;

    fill_snapshot_worker(2, &info, KNOWN_NOW_NS, &worker);

    TEST_ASSERT_EQUAL_INT(2, worker.id);
    TEST_ASSERT_EQUAL_CHAR('B', worker.state);
    TEST_ASSERT_EQUAL_UINT64(40, worker.requests);
    TEST_ASSERT_EQUAL_INT64(7000, worker.busy_ns);
    TEST_ASSERT_EQUAL_INT64(3000, worker.cpu_ns);
    TEST_ASSERT_EQUAL_STRING("/api", worker.route);
    TEST_ASSERT_EQUAL_INT64(12000000, worker.since_ns);
    TEST_ASSERT_EQUAL_INT64(900, worker.lock_wait_ns);
    TEST_ASSERT_EQUAL_UINT64(2, worker.contended);
}

void test_idle_worker_has_no_route_or_time(void) {
    worker_info     info = make_serving_worker();
    snapshot_worker worker;
    info.state = 'I';
    info.route = ROUTE_UNKNOWN;

    fill_snapshot_worker(0, &info, KNOWN_NOW_NS, &worker);

    TEST_ASSERT_NULL(worker.route);
    TEST_ASSERT_EQUAL_INT64(0, worker.since_ns);
}

void test_start_after_snapshot_time_gives_zero_time(void) {
    worker_info     info = make_serving_worker();
    snapshot_worker worker;
    info.serve_start_ns = KNOWN_NOW_NS + 1;

    fill_snapshot_worker(0, &info, KNOWN_NOW_NS, &worker);

    TEST_ASSERT_EQUAL_INT64(0, worker.since_ns);
}

void test_route_totals_and_tau_fill_route_line(void) {
    route_totals   totals = {.requests                  = 6,
                             .total_queue_wait_ns       = 10,
                             .total_service_ns          = 20,
                             .total_cpu_service_ns      = 15,
                             .total_end_to_end_ns       = 30,
                             .total_prediction_error_ns = 4};
    snapshot_route route;

    fill_snapshot_route(ROUTE_SLOW, &totals, 0.25, &route);

    TEST_ASSERT_EQUAL_STRING("/slow", route.name);
    TEST_ASSERT_EQUAL_INT64(250000000, route.tau_ns);
    TEST_ASSERT_EQUAL_UINT64(6, route.requests);
    TEST_ASSERT_EQUAL_INT64(10, route.queue_wait_ns);
    TEST_ASSERT_EQUAL_INT64(20, route.service_ns);
    TEST_ASSERT_EQUAL_INT64(15, route.cpu_ns);
    TEST_ASSERT_EQUAL_INT64(30, route.residence_ns);
    TEST_ASSERT_EQUAL_INT64(4, route.error_ns);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_known_stats_give_expected_line);
    RUN_TEST(test_no_change_gives_zero_rates);
    RUN_TEST(test_zero_interval_gives_zero_rates);
    RUN_TEST(test_serving_worker_gives_route_and_time_on_it);
    RUN_TEST(test_idle_worker_has_no_route_or_time);
    RUN_TEST(test_start_after_snapshot_time_gives_zero_time);
    RUN_TEST(test_route_totals_and_tau_fill_route_line);
    return UNITY_END();
}
