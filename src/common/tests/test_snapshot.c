#include "unity.h"
#include "snapshot.h"
#include "constants.h"

#include <stdint.h>
#include <string.h>

#define SMALL_BUFFER 16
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
        .lock_wait_pct  = 3.14,
        .contended      = 120,
        .uncontended    = 9400,
        .rejected       = 0,
        .queue_count    = 17,
        .requests       = 10000,
        .queue_wait_ns  = 2000,
        .service_ns     = 3000,
        .cpu_ns         = 2500,
        .residence_ns   = 5500,
    };
    return line;
}

static snapshot_worker make_known_worker(void) {
    snapshot_worker worker = {
        .id           = 3,
        .state        = 'R',
        .requests     = 2104,
        .busy_ns      = 900000,
        .cpu_ns       = 850000,
        .route        = "/slow",
        .since_ns     = 41000000,
        .lock_wait_ns = 800000,
        .contended    = 12,
    };
    return worker;
}

static snapshot_route make_known_route(void) {
    snapshot_route route = {
        .name          = "/fast",
        .tau_ns        = 1100000,
        .requests      = 6120,
        .queue_wait_ns = 100,
        .service_ns    = 200,
        .cpu_ns        = 150,
        .residence_ns  = 300,
        .error_ns      = 40,
    };
    return route;
}

static config make_known_config(void) {
    config server_config = {
        .model          = MODEL_POOL,
        .policy         = QUEUE_PRIORITY,
        .num_threads    = 4,
        .queue_capacity = 64,
        .full           = FULL_REJECT,
        .alpha          = 0.5,
        .w              = 1.0,
    };
    return server_config;
}

void test_known_line_matches_expected_text(void) {
    snapshot_line line     = make_known_line();
    const char   *expected = "snap t=12.3 rps=840 lockwait=3.1% contended=120 uncontended=9400 "
                             "rejected=0 q=17 reqs=10000 wait_ns=2000 svc_ns=3000 cpu_ns=2500 "
                             "res_ns=5500\n";

    int length = format_snapshot_line(buffer, sizeof buffer, &line);

    TEST_ASSERT_EQUAL_STRING(expected, buffer);
    TEST_ASSERT_EQUAL_INT((int)strlen(expected), length);
}

void test_counters_print_full_64_bit_values(void) {
    snapshot_line line = make_known_line();
    line.contended     = UINT64_MAX;
    line.uncontended   = 4294967296ULL; /* 2^32, wraps to 0 if printed as 32-bit */
    line.rejected      = 7;

    format_snapshot_line(buffer, sizeof buffer, &line);

    TEST_ASSERT_NOT_NULL(strstr(buffer, " contended=18446744073709551615 "));
    TEST_ASSERT_NOT_NULL(strstr(buffer, " uncontended=4294967296 "));
    TEST_ASSERT_NOT_NULL(strstr(buffer, " rejected=7 "));
}

void test_known_config_matches_expected_text(void) {
    config      server_config = make_known_config();
    const char *expected      = "config pid=4812 model=pool policy=priority workers=4 capacity=64 "
                                "full=reject alpha=0.5 w=1\n";

    int length = format_snapshot_config(buffer, sizeof buffer, &server_config, KNOWN_PID);

    TEST_ASSERT_EQUAL_STRING(expected, buffer);
    TEST_ASSERT_EQUAL_INT((int)strlen(expected), length);
}

void test_config_names_match_the_command_line_flags(void) {
    config server_config = make_known_config();
    server_config.model  = MODEL_THREAD_PER_REQUEST;
    server_config.policy = QUEUE_FIFO;
    server_config.full   = FULL_BLOCK;

    format_snapshot_config(buffer, sizeof buffer, &server_config, KNOWN_PID);

    TEST_ASSERT_NOT_NULL(strstr(buffer, " model=thread "));
    TEST_ASSERT_NOT_NULL(strstr(buffer, " policy=fifo "));
    TEST_ASSERT_NOT_NULL(strstr(buffer, " full=block "));
}

void test_known_worker_matches_expected_text(void) {
    snapshot_worker worker   = make_known_worker();
    const char     *expected = "worker id=3 st=R reqs=2104 busy_ns=900000 cpu_ns=850000 "
                               "route=/slow since_ns=41000000 lockwait_ns=800000 contended=12\n";

    int length = format_snapshot_worker(buffer, sizeof buffer, &worker);

    TEST_ASSERT_EQUAL_STRING(expected, buffer);
    TEST_ASSERT_EQUAL_INT((int)strlen(expected), length);
}

void test_worker_not_serving_prints_a_dash(void) {
    snapshot_worker worker = make_known_worker();
    worker.route           = NULL;

    TEST_ASSERT_NOT_EQUAL(ERROR, format_snapshot_worker(buffer, sizeof buffer, &worker));
    TEST_ASSERT_NOT_NULL(strstr(buffer, " route=- "));
}

void test_known_route_matches_expected_text(void) {
    snapshot_route route    = make_known_route();
    const char    *expected = "route name=/fast tau_ns=1100000 reqs=6120 wait_ns=100 svc_ns=200 "
                              "cpu_ns=150 res_ns=300 err_ns=40\n";

    int length = format_snapshot_route(buffer, sizeof buffer, &route);

    TEST_ASSERT_EQUAL_STRING(expected, buffer);
    TEST_ASSERT_EQUAL_INT((int)strlen(expected), length);
}

void test_line_too_long_for_buffer_is_an_error(void) {
    snapshot_line   line          = make_known_line();
    snapshot_worker worker        = make_known_worker();
    snapshot_route  route         = make_known_route();
    config          server_config = make_known_config();
    char            small[SMALL_BUFFER];

    TEST_ASSERT_EQUAL_INT(ERROR, format_snapshot_line(small, sizeof small, &line));
    TEST_ASSERT_EQUAL_INT(ERROR, format_snapshot_worker(small, sizeof small, &worker));
    TEST_ASSERT_EQUAL_INT(ERROR, format_snapshot_route(small, sizeof small, &route));
    TEST_ASSERT_EQUAL_INT(ERROR,
                          format_snapshot_config(small, sizeof small, &server_config, KNOWN_PID));
}

void test_null_arguments_are_an_error(void) {
    snapshot_line   line          = make_known_line();
    snapshot_worker worker        = make_known_worker();
    snapshot_route  route         = make_known_route();
    config          server_config = make_known_config();

    TEST_ASSERT_EQUAL_INT(ERROR, format_snapshot_line(NULL, sizeof buffer, &line));
    TEST_ASSERT_EQUAL_INT(ERROR, format_snapshot_line(buffer, sizeof buffer, NULL));
    TEST_ASSERT_EQUAL_INT(ERROR, format_snapshot_worker(NULL, sizeof buffer, &worker));
    TEST_ASSERT_EQUAL_INT(ERROR, format_snapshot_worker(buffer, sizeof buffer, NULL));
    TEST_ASSERT_EQUAL_INT(ERROR, format_snapshot_route(NULL, sizeof buffer, &route));
    TEST_ASSERT_EQUAL_INT(ERROR, format_snapshot_route(buffer, sizeof buffer, NULL));
    TEST_ASSERT_EQUAL_INT(ERROR,
                          format_snapshot_config(NULL, sizeof buffer, &server_config, KNOWN_PID));
    TEST_ASSERT_EQUAL_INT(ERROR, format_snapshot_config(buffer, sizeof buffer, NULL, KNOWN_PID));

    route.name = NULL;
    TEST_ASSERT_EQUAL_INT(ERROR, format_snapshot_route(buffer, sizeof buffer, &route));
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_known_line_matches_expected_text);
    RUN_TEST(test_counters_print_full_64_bit_values);
    RUN_TEST(test_known_config_matches_expected_text);
    RUN_TEST(test_config_names_match_the_command_line_flags);
    RUN_TEST(test_known_worker_matches_expected_text);
    RUN_TEST(test_worker_not_serving_prints_a_dash);
    RUN_TEST(test_known_route_matches_expected_text);
    RUN_TEST(test_line_too_long_for_buffer_is_an_error);
    RUN_TEST(test_null_arguments_are_an_error);
    return UNITY_END();
}
