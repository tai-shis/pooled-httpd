#include "unity.h"
#include "constants.h"
#include "parse.h"
#include "snapshot.h"

#include <stdint.h>
#include <string.h>

#define KNOWN_PID 4812

static char buffer[SNAPSHOT_LINE_MAX];

void setUp(void) {
    memset(buffer, 0, sizeof buffer);
}

void tearDown(void) {
}

static snapshot_line make_known_line(void) {
    snapshot_line line = {
        .elapsed_s      = 12.3,
        .requests_per_s = 840.0,
        .lock_wait_pct  = 3.1,
        .contended      = 120,
        .uncontended    = 9400,
        .rejected       = 7,
        .queue_count    = 17,
        .requests       = UINT64_MAX,
        .queue_wait_ns  = 2000,
        .service_ns     = 3000,
        .cpu_ns         = 2500,
        .residence_ns   = INT64_MAX,
    };
    return line;
}

static snapshot_worker make_known_worker(const char *route) {
    snapshot_worker worker = {
        .id           = 3,
        .state        = WORKER_RUNNING,
        .requests     = 2104,
        .busy_ns      = 900000,
        .cpu_ns       = 850000,
        .route        = route,
        .since_ns     = 41000000,
        .lock_wait_ns = 800000,
        .contended    = 12,
    };
    return worker;
}

static snapshot_route make_known_route(void) {
    snapshot_route route = {
        .name          = "/bimodal",
        .tau_ns        = 1100000,
        .requests      = 6120,
        .queue_wait_ns = 100,
        .service_ns    = 200,
        .cpu_ns        = 150,
        .residence_ns  = 300,
        .error_ns      = 50,
    };
    return route;
}

void test_get_line_kind_known_words(void) {
    TEST_ASSERT_EQUAL_INT(LINE_CONFIG, get_line_kind("config pid=1"));
    TEST_ASSERT_EQUAL_INT(LINE_SNAP, get_line_kind("snap t=0.1"));
    TEST_ASSERT_EQUAL_INT(LINE_WORKER, get_line_kind("worker id=0"));
    TEST_ASSERT_EQUAL_INT(LINE_ROUTE, get_line_kind("route name=/fast"));
    TEST_ASSERT_EQUAL_INT(LINE_END, get_line_kind("end\n"));
    TEST_ASSERT_EQUAL_INT(LINE_END, get_line_kind("end"));
}

void test_get_line_kind_unknown_words(void) {
    TEST_ASSERT_EQUAL_INT(LINE_UNKNOWN, get_line_kind("snapshot t=0.1"));
    TEST_ASSERT_EQUAL_INT(LINE_UNKNOWN, get_line_kind("ending\n"));
    TEST_ASSERT_EQUAL_INT(LINE_UNKNOWN, get_line_kind(" end\n"));
    TEST_ASSERT_EQUAL_INT(LINE_UNKNOWN, get_line_kind(""));
    TEST_ASSERT_EQUAL_INT(LINE_UNKNOWN, get_line_kind(NULL));
}

void test_parse_config_line_round_trip(void) {
    config      server_config = {0};
    view_config parsed;

    server_config.model          = MODEL_POOL;
    server_config.policy         = QUEUE_PRIORITY;
    server_config.full           = FULL_REJECT;
    server_config.num_threads    = 8;
    server_config.queue_capacity = 64;
    server_config.alpha          = 0.25;
    server_config.w              = 2.0;
    format_snapshot_config(buffer, sizeof buffer, &server_config, KNOWN_PID);

    TEST_ASSERT_EQUAL_INT(SUCCESS, parse_config_line(buffer, &parsed));
    TEST_ASSERT_EQUAL_INT64(KNOWN_PID, parsed.pid);
    TEST_ASSERT_EQUAL_STRING("pool", parsed.model);
    TEST_ASSERT_EQUAL_STRING("priority", parsed.policy);
    TEST_ASSERT_EQUAL_STRING("reject", parsed.full);
    TEST_ASSERT_EQUAL_INT(8, parsed.workers);
    TEST_ASSERT_EQUAL_size_t(64, parsed.capacity);
    TEST_ASSERT_EQUAL_DOUBLE(0.25, parsed.alpha);
    TEST_ASSERT_EQUAL_DOUBLE(2.0, parsed.w);
}

void test_parse_snap_line_round_trip(void) {
    snapshot_line known = make_known_line();
    snapshot_line parsed;

    format_snapshot_line(buffer, sizeof buffer, &known);

    TEST_ASSERT_EQUAL_INT(SUCCESS, parse_snap_line(buffer, &parsed));
    TEST_ASSERT_EQUAL_DOUBLE(12.3, parsed.elapsed_s);
    TEST_ASSERT_EQUAL_DOUBLE(840.0, parsed.requests_per_s);
    TEST_ASSERT_EQUAL_DOUBLE(3.1, parsed.lock_wait_pct);
    TEST_ASSERT_EQUAL_UINT64(120, parsed.contended);
    TEST_ASSERT_EQUAL_UINT64(9400, parsed.uncontended);
    TEST_ASSERT_EQUAL_UINT64(7, parsed.rejected);
    TEST_ASSERT_EQUAL_size_t(17, parsed.queue_count);
    TEST_ASSERT_EQUAL_UINT64(UINT64_MAX, parsed.requests);
    TEST_ASSERT_EQUAL_INT64(2000, parsed.queue_wait_ns);
    TEST_ASSERT_EQUAL_INT64(3000, parsed.service_ns);
    TEST_ASSERT_EQUAL_INT64(2500, parsed.cpu_ns);
    TEST_ASSERT_EQUAL_INT64(INT64_MAX, parsed.residence_ns);
}

void test_parse_worker_line_round_trip(void) {
    snapshot_worker known = make_known_worker("/slow");
    view_worker     parsed;

    format_snapshot_worker(buffer, sizeof buffer, &known);

    TEST_ASSERT_EQUAL_INT(SUCCESS, parse_worker_line(buffer, &parsed));
    TEST_ASSERT_EQUAL_INT(3, parsed.id);
    TEST_ASSERT_EQUAL_CHAR(WORKER_RUNNING, parsed.state);
    TEST_ASSERT_EQUAL_UINT64(2104, parsed.requests);
    TEST_ASSERT_EQUAL_INT64(900000, parsed.busy_ns);
    TEST_ASSERT_EQUAL_INT64(850000, parsed.cpu_ns);
    TEST_ASSERT_EQUAL_STRING("/slow", parsed.route);
    TEST_ASSERT_EQUAL_INT64(41000000, parsed.since_ns);
    TEST_ASSERT_EQUAL_INT64(800000, parsed.lock_wait_ns);
    TEST_ASSERT_EQUAL_UINT64(12, parsed.contended);
}

void test_parse_worker_line_not_serving(void) {
    snapshot_worker known = make_known_worker(NULL);
    view_worker     parsed;

    format_snapshot_worker(buffer, sizeof buffer, &known);

    TEST_ASSERT_EQUAL_INT(SUCCESS, parse_worker_line(buffer, &parsed));
    TEST_ASSERT_EQUAL_STRING("-", parsed.route);
}

void test_parse_route_line_round_trip(void) {
    snapshot_route known = make_known_route();
    view_route     parsed;

    format_snapshot_route(buffer, sizeof buffer, &known);

    TEST_ASSERT_EQUAL_INT(SUCCESS, parse_route_line(buffer, &parsed));
    TEST_ASSERT_EQUAL_STRING("/bimodal", parsed.name);
    TEST_ASSERT_EQUAL_INT64(1100000, parsed.tau_ns);
    TEST_ASSERT_EQUAL_UINT64(6120, parsed.requests);
    TEST_ASSERT_EQUAL_INT64(100, parsed.queue_wait_ns);
    TEST_ASSERT_EQUAL_INT64(200, parsed.service_ns);
    TEST_ASSERT_EQUAL_INT64(150, parsed.cpu_ns);
    TEST_ASSERT_EQUAL_INT64(300, parsed.residence_ns);
    TEST_ASSERT_EQUAL_INT64(50, parsed.error_ns);
}

void test_parse_lines_without_newline(void) {
    view_route route;

    TEST_ASSERT_EQUAL_INT(SUCCESS, parse_route_line("route name=/fast tau_ns=1 reqs=2 wait_ns=3 "
                                                    "svc_ns=4 cpu_ns=5 res_ns=6 err_ns=7",
                                                    &route));
}

void test_parse_lines_malformed(void) {
    snapshot_line line;
    view_worker   worker;
    view_route    route;
    view_config   parsed_config;

    // cut off partway, as when a line is longer than the read buffer
    TEST_ASSERT_EQUAL_INT(ERROR, parse_snap_line("snap t=1.0 rps=5 lockwait=0.0%", &line));
    // a field with letters where a number belongs
    TEST_ASSERT_EQUAL_INT(ERROR, parse_worker_line("worker id=x st=I reqs=0 busy_ns=0 cpu_ns=0 "
                                                   "route=- since_ns=0 lockwait_ns=0 contended=0",
                                                   &worker));
    // extra text after the last field
    TEST_ASSERT_EQUAL_INT(ERROR, parse_route_line("route name=/fast tau_ns=1 reqs=2 wait_ns=3 "
                                                  "svc_ns=4 cpu_ns=5 res_ns=6 err_ns=7 extra=8\n",
                                                  &route));
    // fields out of order
    TEST_ASSERT_EQUAL_INT(ERROR, parse_config_line("config model=pool pid=1 policy=fifo workers=4 "
                                                   "capacity=64 full=block alpha=0.5 w=1\n",
                                                   &parsed_config));
    // the wrong kind of line
    TEST_ASSERT_EQUAL_INT(ERROR, parse_snap_line("end\n", &line));
    TEST_ASSERT_EQUAL_INT(ERROR, parse_route_line("garbage\n", &route));
}

void test_parse_lines_null_arguments(void) {
    snapshot_line line;

    TEST_ASSERT_EQUAL_INT(ERROR, parse_snap_line(NULL, &line));
    TEST_ASSERT_EQUAL_INT(ERROR, parse_snap_line("snap", NULL));
    TEST_ASSERT_EQUAL_INT(ERROR, parse_worker_line(NULL, NULL));
    TEST_ASSERT_EQUAL_INT(ERROR, parse_route_line(NULL, NULL));
    TEST_ASSERT_EQUAL_INT(ERROR, parse_config_line(NULL, NULL));
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_get_line_kind_known_words);
    RUN_TEST(test_get_line_kind_unknown_words);
    RUN_TEST(test_parse_config_line_round_trip);
    RUN_TEST(test_parse_snap_line_round_trip);
    RUN_TEST(test_parse_worker_line_round_trip);
    RUN_TEST(test_parse_worker_line_not_serving);
    RUN_TEST(test_parse_route_line_round_trip);
    RUN_TEST(test_parse_lines_without_newline);
    RUN_TEST(test_parse_lines_malformed);
    RUN_TEST(test_parse_lines_null_arguments);
    return UNITY_END();
}
