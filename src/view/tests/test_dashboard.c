#include "unity.h"
#include "constants.h"
#include "dashboard.h"

#include <stdio.h>
#include <string.h>

#define LINE_TEXT_MAX 256
#define TWO_WORKER_CONFIG                                                                          \
    "config pid=1 model=pool policy=fifo workers=2 capacity=8 full=block alpha=0.5 w=1\n"
#define THREAD_MODEL_CONFIG                                                                        \
    "config pid=1 model=thread policy=fifo workers=2 capacity=8 full=block alpha=0.5 w=1\n"
#define ROUTE_LINE                                                                                 \
    "route name=/fast tau_ns=1 reqs=2 wait_ns=3 svc_ns=4 cpu_ns=5 res_ns=6 err_ns=7\n"
#define END_LINE "end\n"

static dashboard d;

void setUp(void) {
    dashboard_initialize(&d);
}

void tearDown(void) {
}

static void add_snap(double elapsed_s) {
    char line[LINE_TEXT_MAX];

    snprintf(line, sizeof line,
             "snap t=%.1f rps=0 lockwait=0.0%% contended=0 uncontended=0 rejected=0 q=0 reqs=0 "
             "wait_ns=0 svc_ns=0 cpu_ns=0 res_ns=0\n",
             elapsed_s);
    TEST_ASSERT_EQUAL_INT(FALSE, dashboard_handle_line(&d, line));
}

static void add_worker(int id, long busy_ns, long cpu_ns, long since_ns) {
    char line[LINE_TEXT_MAX];

    snprintf(line, sizeof line,
             "worker id=%d st=R reqs=0 busy_ns=%ld cpu_ns=%ld route=/fast since_ns=%ld "
             "lockwait_ns=0 contended=0\n",
             id, busy_ns, cpu_ns, since_ns);
    TEST_ASSERT_EQUAL_INT(FALSE, dashboard_handle_line(&d, line));
}

/* a full two-worker block, where worker 0 has the given times and worker 1 is idle */
static int add_two_worker_block(double elapsed_s, long busy_ns, long cpu_ns, long since_ns) {
    add_snap(elapsed_s);
    add_worker(0, busy_ns, cpu_ns, since_ns);
    add_worker(1, 0, 0, 0);
    dashboard_handle_line(&d, ROUTE_LINE);
    return dashboard_handle_line(&d, END_LINE);
}

void test_dashboard_handle_line_config_redraws(void) {
    TEST_ASSERT_EQUAL_INT(TRUE, dashboard_handle_line(&d, TWO_WORKER_CONFIG));
    TEST_ASSERT_TRUE(d.has_config);
    TEST_ASSERT_EQUAL_INT(2, d.config.workers);
}

void test_dashboard_handle_line_complete_block(void) {
    dashboard_handle_line(&d, TWO_WORKER_CONFIG);

    TEST_ASSERT_EQUAL_INT(TRUE, add_two_worker_block(1.0, 0, 0, 0));
    TEST_ASSERT_TRUE(d.has_latest);
    TEST_ASSERT_EQUAL_INT(2, d.latest.worker_count);
    TEST_ASSERT_EQUAL_INT(1, d.latest.route_count);
    TEST_ASSERT_EQUAL_STRING("/fast", d.latest.routes[0].name);
}

void test_dashboard_handle_line_missing_worker(void) {
    dashboard_handle_line(&d, TWO_WORKER_CONFIG);
    add_snap(1.0);
    add_worker(0, 0, 0, 0);
    dashboard_handle_line(&d, ROUTE_LINE);

    TEST_ASSERT_EQUAL_INT(FALSE, dashboard_handle_line(&d, END_LINE));
    TEST_ASSERT_FALSE(d.has_latest);
}

void test_dashboard_handle_line_malformed_route(void) {
    dashboard_handle_line(&d, TWO_WORKER_CONFIG);
    add_snap(1.0);
    add_worker(0, 0, 0, 0);
    add_worker(1, 0, 0, 0);
    dashboard_handle_line(&d, "route name=/fast tau_ns=oops\n");

    TEST_ASSERT_EQUAL_INT(FALSE, dashboard_handle_line(&d, END_LINE));
    TEST_ASSERT_FALSE(d.has_latest);
}

void test_dashboard_handle_line_unknown_line_skipped(void) {
    dashboard_handle_line(&d, TWO_WORKER_CONFIG);
    add_snap(1.0);
    add_worker(0, 0, 0, 0);
    TEST_ASSERT_EQUAL_INT(FALSE, dashboard_handle_line(&d, "something new=1\n"));
    add_worker(1, 0, 0, 0);

    TEST_ASSERT_EQUAL_INT(TRUE, dashboard_handle_line(&d, END_LINE));
}

void test_dashboard_handle_line_end_without_snap(void) {
    dashboard_handle_line(&d, TWO_WORKER_CONFIG);
    add_worker(0, 0, 0, 0);
    add_worker(1, 0, 0, 0);

    TEST_ASSERT_EQUAL_INT(FALSE, dashboard_handle_line(&d, END_LINE));
}

void test_dashboard_handle_line_thread_model_has_no_workers(void) {
    dashboard_handle_line(&d, THREAD_MODEL_CONFIG);
    add_snap(1.0);
    dashboard_handle_line(&d, ROUTE_LINE);

    TEST_ASSERT_EQUAL_INT(TRUE, dashboard_handle_line(&d, END_LINE));
}

void test_dashboard_get_worker_pct_first_block(void) {
    dashboard_handle_line(&d, TWO_WORKER_CONFIG);
    add_two_worker_block(1.0, 0, 0, 0);

    TEST_ASSERT_EQUAL_DOUBLE(NO_VALUE, dashboard_get_worker_cpu_pct(&d, 0));
    TEST_ASSERT_EQUAL_DOUBLE(NO_VALUE, dashboard_get_worker_busy_pct(&d, 0));
}

void test_dashboard_get_worker_pct_over_interval(void) {
    dashboard_handle_line(&d, TWO_WORKER_CONFIG);
    add_two_worker_block(1.0, 0, 0, 0);
    // 100 ms later: 50 ms more CPU, one 20 ms request done and 30 ms into the next
    add_two_worker_block(1.1, 20000000, 50000000, 30000000);

    TEST_ASSERT_DOUBLE_WITHIN(0.01, 50.0, dashboard_get_worker_cpu_pct(&d, 0));
    TEST_ASSERT_DOUBLE_WITHIN(0.01, 50.0, dashboard_get_worker_busy_pct(&d, 0));
    TEST_ASSERT_EQUAL_DOUBLE(0.0, dashboard_get_worker_cpu_pct(&d, 1));
}

void test_dashboard_get_worker_pct_clamped(void) {
    dashboard_handle_line(&d, TWO_WORKER_CONFIG);
    add_two_worker_block(1.0, 0, 0, 0);
    add_two_worker_block(1.1, 0, 300000000, 0);

    TEST_ASSERT_EQUAL_DOUBLE(PERCENT, dashboard_get_worker_cpu_pct(&d, 0));
}

void test_dashboard_get_worker_pct_bad_index(void) {
    dashboard_handle_line(&d, TWO_WORKER_CONFIG);
    add_two_worker_block(1.0, 0, 0, 0);
    add_two_worker_block(1.1, 0, 0, 0);

    TEST_ASSERT_EQUAL_DOUBLE(NO_VALUE, dashboard_get_worker_cpu_pct(&d, 2));
    TEST_ASSERT_EQUAL_DOUBLE(NO_VALUE, dashboard_get_worker_busy_pct(&d, -1));
    TEST_ASSERT_EQUAL_DOUBLE(NO_VALUE, dashboard_get_worker_cpu_pct(NULL, 0));
}

/* a thread-model block, which needs no worker lines */
static void add_thread_block(double elapsed_s, int rejected) {
    char line[LINE_TEXT_MAX];

    snprintf(line, sizeof line,
             "snap t=%.1f rps=840 lockwait=2.5%% contended=0 uncontended=0 rejected=%d q=17 "
             "reqs=0 wait_ns=0 svc_ns=0 cpu_ns=0 res_ns=0\n",
             elapsed_s, rejected);
    dashboard_handle_line(&d, line);
    dashboard_handle_line(&d, END_LINE);
}

void test_dashboard_handle_line_adds_history_samples(void) {
    dashboard_handle_line(&d, THREAD_MODEL_CONFIG);
    add_thread_block(1.0, 0);

    TEST_ASSERT_EQUAL_INT(1, d.requests_per_s.count);
    TEST_ASSERT_EQUAL_DOUBLE(840.0, history_get(&d.requests_per_s, 0));
    TEST_ASSERT_EQUAL_DOUBLE(17.0, history_get(&d.queue_count, 0));
    TEST_ASSERT_EQUAL_DOUBLE(2.5, history_get(&d.lock_wait_pct, 0));
    TEST_ASSERT_EQUAL_DOUBLE(0.0, history_get(&d.rejected_per_s, 0));
}

void test_dashboard_handle_line_rejected_per_second(void) {
    dashboard_handle_line(&d, THREAD_MODEL_CONFIG);
    add_thread_block(1.0, 10);
    add_thread_block(1.5, 30);

    TEST_ASSERT_DOUBLE_WITHIN(0.01, 40.0, history_get(&d.rejected_per_s, 0));
}

void test_dashboard_handle_line_incomplete_block_adds_no_sample(void) {
    dashboard_handle_line(&d, TWO_WORKER_CONFIG);
    add_snap(1.0);
    dashboard_handle_line(&d, END_LINE);

    TEST_ASSERT_EQUAL_INT(0, d.requests_per_s.count);
}

void test_dashboard_handle_line_config_clears_history(void) {
    dashboard_handle_line(&d, THREAD_MODEL_CONFIG);
    add_thread_block(1.0, 0);
    dashboard_handle_line(&d, THREAD_MODEL_CONFIG);

    TEST_ASSERT_EQUAL_INT(0, d.requests_per_s.count);
    TEST_ASSERT_EQUAL_INT(0, d.rejected_per_s.count);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_dashboard_handle_line_config_redraws);
    RUN_TEST(test_dashboard_handle_line_complete_block);
    RUN_TEST(test_dashboard_handle_line_missing_worker);
    RUN_TEST(test_dashboard_handle_line_malformed_route);
    RUN_TEST(test_dashboard_handle_line_unknown_line_skipped);
    RUN_TEST(test_dashboard_handle_line_end_without_snap);
    RUN_TEST(test_dashboard_handle_line_thread_model_has_no_workers);
    RUN_TEST(test_dashboard_handle_line_adds_history_samples);
    RUN_TEST(test_dashboard_handle_line_rejected_per_second);
    RUN_TEST(test_dashboard_handle_line_incomplete_block_adds_no_sample);
    RUN_TEST(test_dashboard_handle_line_config_clears_history);
    RUN_TEST(test_dashboard_get_worker_pct_first_block);
    RUN_TEST(test_dashboard_get_worker_pct_over_interval);
    RUN_TEST(test_dashboard_get_worker_pct_clamped);
    RUN_TEST(test_dashboard_get_worker_pct_bad_index);
    return UNITY_END();
}
