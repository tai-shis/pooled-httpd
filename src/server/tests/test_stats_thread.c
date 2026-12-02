#include "unity.h"
#include "stats_thread.h"

#include <string.h>

/* 9 workers plus the acceptor */
#define KNOWN_THREAD_COUNT 10
#define KNOWN_INTERVAL_NS 100000000L
#define KNOWN_ELAPSED_NS 12300000000L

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

static void print_line(const stats_snapshot *previous, const stats_snapshot *current,
                       const snapshot_timing *timing, const char *worker_states) {
    snapshot_line line;
    fill_snapshot_line(previous, current, timing, worker_states, &line);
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
                                .total_lock_wait_ns     = 36000000,
                                .lock_contended_count   = 120,
                                .lock_uncontended_count = 9400,
                                .total_rejected         = 2};
    snapshot_timing timing   = make_known_timing();

    print_line(&previous, &current, &timing, "RRIBIRRLI");

    TEST_ASSERT_EQUAL_STRING("t=12.3 rps=840 lockwait=3.1% contended=120 uncontended=9400 "
                             "rejected=2 w=RRIBIRRLI\n",
                             buffer);
}

void test_no_change_gives_zero_rates(void) {
    stats_snapshot  totals = {.requests = 500, .total_lock_wait_ns = 7000000};
    snapshot_timing timing = make_known_timing();

    print_line(&totals, &totals, &timing, "IIII");

    TEST_ASSERT_NOT_NULL(strstr(buffer, " rps=0 lockwait=0.0% "));
}

void test_zero_interval_gives_zero_rates(void) {
    stats_snapshot  previous = {0};
    stats_snapshot  current  = {.requests = 50, .total_lock_wait_ns = 1000000};
    snapshot_timing timing   = make_known_timing();
    timing.interval_ns       = 0;

    print_line(&previous, &current, &timing, "R");

    TEST_ASSERT_NOT_NULL(strstr(buffer, " rps=0 lockwait=0.0% "));
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_known_stats_give_expected_line);
    RUN_TEST(test_no_change_gives_zero_rates);
    RUN_TEST(test_zero_interval_gives_zero_rates);
    return UNITY_END();
}
