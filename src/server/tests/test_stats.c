#include "unity.h"
#include "stats.h"

#include <pthread.h>
#include <string.h>

#define THREAD_COUNT 8
#define UPDATES_PER_THREAD 10000
#define TOTAL_UPDATES ((uint64_t)THREAD_COUNT * UPDATES_PER_THREAD)

static stats *s;

void setUp(void) {
    s = initialize_stats();
}

void tearDown(void) {
    free_stats(s);
}

static request_sample make_sample(int64_t queue_wait_ns, int64_t service_ns, int64_t cpu_service_ns,
                                  int64_t end_to_end_ns) {
    request_sample sample = {
        .queue_wait_ns  = queue_wait_ns,
        .service_ns     = service_ns,
        .cpu_service_ns = cpu_service_ns,
        .end_to_end_ns  = end_to_end_ns,
    };
    return sample;
}

static queue_lock_wait make_lock_wait(bool contended, int64_t wait_ns) {
    queue_lock_wait lock_wait = {.contended = contended, .wait_ns = wait_ns};
    return lock_wait;
}

static stats_snapshot take_snapshot(stats *source) {
    stats_snapshot snapshot;
    memset(&snapshot, 0xAB, sizeof snapshot); /* junk in, so every field must be written */
    stats_copy_snapshot(source, &snapshot);
    return snapshot;
}

static void assert_snapshot_is_zero(const stats_snapshot *snapshot) {
    TEST_ASSERT_EQUAL_UINT64(0, snapshot->requests);
    TEST_ASSERT_EQUAL_INT64(0, snapshot->total_queue_wait_ns);
    TEST_ASSERT_EQUAL_INT64(0, snapshot->total_service_ns);
    TEST_ASSERT_EQUAL_INT64(0, snapshot->total_cpu_service_ns);
    TEST_ASSERT_EQUAL_INT64(0, snapshot->total_end_to_end_ns);
    TEST_ASSERT_EQUAL_INT64(0, snapshot->total_lock_wait_ns);
    TEST_ASSERT_EQUAL_UINT64(0, snapshot->total_rejected);
    TEST_ASSERT_EQUAL_UINT64(0, snapshot->lock_uncontended_count);
    TEST_ASSERT_EQUAL_UINT64(0, snapshot->lock_contended_count);
    for (int route = 0; route < ROUTE_COUNT; route++) {
        TEST_ASSERT_EQUAL_UINT64(0, snapshot->routes[route].requests);
        TEST_ASSERT_EQUAL_INT64(0, snapshot->routes[route].total_queue_wait_ns);
        TEST_ASSERT_EQUAL_INT64(0, snapshot->routes[route].total_service_ns);
        TEST_ASSERT_EQUAL_INT64(0, snapshot->routes[route].total_cpu_service_ns);
        TEST_ASSERT_EQUAL_INT64(0, snapshot->routes[route].total_end_to_end_ns);
        TEST_ASSERT_EQUAL_INT64(0, snapshot->routes[route].total_prediction_error_ns);
    }
}

static request_sample make_route_sample(route_id route, int64_t base_ns) {
    request_sample sample      = make_sample(base_ns, base_ns * 2, base_ns * 3, base_ns * 4);
    sample.route               = route;
    sample.prediction_error_ns = base_ns * 5;
    return sample;
}

static void test_initialize_stats_succeeds(void) {
    TEST_ASSERT_NOT_NULL(s);
}

static void test_starts_at_zero(void) {
    stats_snapshot snapshot = take_snapshot(s);
    assert_snapshot_is_zero(&snapshot);
}

static void test_known_requests_give_expected_totals(void) {
    request_sample first  = make_sample(100, 2000, 500, 2100);
    request_sample second = make_sample(300, 4000, 1500, 4300);
    stats_record_request(s, &first);
    stats_record_request(s, &second);

    stats_snapshot snapshot = take_snapshot(s);
    TEST_ASSERT_EQUAL_UINT64(2, snapshot.requests);
    TEST_ASSERT_EQUAL_INT64(400, snapshot.total_queue_wait_ns);
    TEST_ASSERT_EQUAL_INT64(6000, snapshot.total_service_ns);
    TEST_ASSERT_EQUAL_INT64(2000, snapshot.total_cpu_service_ns);
    TEST_ASSERT_EQUAL_INT64(6400, snapshot.total_end_to_end_ns);

    /* averages are total / count */
    TEST_ASSERT_EQUAL_INT64(200, snapshot.total_queue_wait_ns / (int64_t)snapshot.requests);
    TEST_ASSERT_EQUAL_INT64(3000, snapshot.total_service_ns / (int64_t)snapshot.requests);
}

static void test_requests_leave_other_counters_alone(void) {
    request_sample sample = make_sample(1, 2, 3, 4);
    stats_record_request(s, &sample);

    stats_snapshot snapshot = take_snapshot(s);
    TEST_ASSERT_EQUAL_INT64(0, snapshot.total_lock_wait_ns);
    TEST_ASSERT_EQUAL_UINT64(0, snapshot.lock_contended_count);
    TEST_ASSERT_EQUAL_UINT64(0, snapshot.lock_uncontended_count);
    TEST_ASSERT_EQUAL_UINT64(0, snapshot.total_rejected);
}

static void test_lock_waits_split_by_contention(void) {
    int64_t contended_waits[] = {10, 20, 30};
    for (int index = 0; index < 3; index++) {
        queue_lock_wait lock_wait = make_lock_wait(true, contended_waits[index]);
        stats_record_lock_wait(s, &lock_wait);
    }
    for (int index = 0; index < 2; index++) {
        queue_lock_wait lock_wait = make_lock_wait(false, 0);
        stats_record_lock_wait(s, &lock_wait);
    }

    stats_snapshot snapshot = take_snapshot(s);
    TEST_ASSERT_EQUAL_UINT64(3, snapshot.lock_contended_count);
    TEST_ASSERT_EQUAL_UINT64(2, snapshot.lock_uncontended_count);
    TEST_ASSERT_EQUAL_INT64(60, snapshot.total_lock_wait_ns);
    TEST_ASSERT_EQUAL_UINT64(0, snapshot.requests);
}

static void test_rejections_counted(void) {
    stats_record_rejection(s);
    stats_record_rejection(s);

    stats_snapshot snapshot = take_snapshot(s);
    TEST_ASSERT_EQUAL_UINT64(2, snapshot.total_rejected);
    TEST_ASSERT_EQUAL_UINT64(0, snapshot.requests);
}

/* --no-stats passes NULL everywhere, so every call must be a safe no-op. */
static void test_null_arguments_ignored(void) {
    request_sample  sample    = make_sample(1, 2, 3, 4);
    queue_lock_wait lock_wait = make_lock_wait(true, 5);

    stats_record_request(NULL, &sample);
    stats_record_lock_wait(NULL, &lock_wait);
    stats_record_rejection(NULL);
    stats_record_request(s, NULL);
    stats_record_lock_wait(s, NULL);
    stats_copy_snapshot(s, NULL);
    free_stats(NULL);

    stats_snapshot from_null = take_snapshot(NULL);
    assert_snapshot_is_zero(&from_null);

    stats_snapshot from_stats = take_snapshot(s);
    assert_snapshot_is_zero(&from_stats);
}

static void *record_many(void *arg) {
    stats          *shared    = arg;
    request_sample  sample    = make_sample(1, 2, 3, 4);
    queue_lock_wait contended = make_lock_wait(true, 5);
    queue_lock_wait free_lock = make_lock_wait(false, 0);

    for (int update = 0; update < UPDATES_PER_THREAD; update++) {
        stats_record_request(shared, &sample);
        stats_record_lock_wait(shared, update % 2 == 0 ? &contended : &free_lock);
        stats_record_rejection(shared);
    }
    return NULL;
}

static void test_concurrent_updates_give_exact_totals(void) {
    pthread_t threads[THREAD_COUNT];
    for (int index = 0; index < THREAD_COUNT; index++) {
        TEST_ASSERT_EQUAL_INT(0, pthread_create(&threads[index], NULL, record_many, s));
    }
    for (int index = 0; index < THREAD_COUNT; index++) {
        pthread_join(threads[index], NULL);
    }

    stats_snapshot snapshot = take_snapshot(s);
    TEST_ASSERT_EQUAL_UINT64(TOTAL_UPDATES, snapshot.requests);
    TEST_ASSERT_EQUAL_INT64((int64_t)TOTAL_UPDATES * 1, snapshot.total_queue_wait_ns);
    TEST_ASSERT_EQUAL_INT64((int64_t)TOTAL_UPDATES * 2, snapshot.total_service_ns);
    TEST_ASSERT_EQUAL_INT64((int64_t)TOTAL_UPDATES * 3, snapshot.total_cpu_service_ns);
    TEST_ASSERT_EQUAL_INT64((int64_t)TOTAL_UPDATES * 4, snapshot.total_end_to_end_ns);
    TEST_ASSERT_EQUAL_UINT64(TOTAL_UPDATES / 2, snapshot.lock_contended_count);
    TEST_ASSERT_EQUAL_UINT64(TOTAL_UPDATES / 2, snapshot.lock_uncontended_count);
    TEST_ASSERT_EQUAL_INT64((int64_t)(TOTAL_UPDATES / 2) * 5, snapshot.total_lock_wait_ns);
    TEST_ASSERT_EQUAL_UINT64(TOTAL_UPDATES, snapshot.total_rejected);
}

static void test_requests_add_to_their_own_route(void) {
    request_sample slow_first  = make_route_sample(ROUTE_SLOW, 10);
    request_sample slow_second = make_route_sample(ROUTE_SLOW, 20);
    request_sample api         = make_route_sample(ROUTE_API, 100);

    stats_record_request(s, &slow_first);
    stats_record_request(s, &slow_second);
    stats_record_request(s, &api);

    stats_snapshot snapshot = take_snapshot(s);
    route_totals  *slow     = &snapshot.routes[ROUTE_SLOW];
    TEST_ASSERT_EQUAL_UINT64(2, slow->requests);
    TEST_ASSERT_EQUAL_INT64(30, slow->total_queue_wait_ns);
    TEST_ASSERT_EQUAL_INT64(60, slow->total_service_ns);
    TEST_ASSERT_EQUAL_INT64(90, slow->total_cpu_service_ns);
    TEST_ASSERT_EQUAL_INT64(120, slow->total_end_to_end_ns);
    TEST_ASSERT_EQUAL_INT64(150, slow->total_prediction_error_ns);

    TEST_ASSERT_EQUAL_UINT64(1, snapshot.routes[ROUTE_API].requests);
    TEST_ASSERT_EQUAL_INT64(500, snapshot.routes[ROUTE_API].total_prediction_error_ns);
    TEST_ASSERT_EQUAL_UINT64(0, snapshot.routes[ROUTE_FAST].requests);
    TEST_ASSERT_EQUAL_UINT64(3, snapshot.requests);
}

static void test_invalid_route_counts_only_in_totals(void) {
    request_sample unknown = make_route_sample(ROUTE_UNKNOWN, 10);

    stats_record_request(s, &unknown);

    stats_snapshot snapshot = take_snapshot(s);
    TEST_ASSERT_EQUAL_UINT64(1, snapshot.requests);
    for (int route = 0; route < ROUTE_COUNT; route++) {
        TEST_ASSERT_EQUAL_UINT64(0, snapshot.routes[route].requests);
    }
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_initialize_stats_succeeds);
    RUN_TEST(test_starts_at_zero);
    RUN_TEST(test_known_requests_give_expected_totals);
    RUN_TEST(test_requests_leave_other_counters_alone);
    RUN_TEST(test_lock_waits_split_by_contention);
    RUN_TEST(test_rejections_counted);
    RUN_TEST(test_null_arguments_ignored);
    RUN_TEST(test_concurrent_updates_give_exact_totals);
    RUN_TEST(test_requests_add_to_their_own_route);
    RUN_TEST(test_invalid_route_counts_only_in_totals);
    return UNITY_END();
}
