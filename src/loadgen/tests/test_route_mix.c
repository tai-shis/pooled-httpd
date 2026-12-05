#include <limits.h>
#include <string.h>

#include "unity.h"
#include "../include/route_mix.h"

#define DRAWS 130000
/* 1% of DRAWS; expected shares are 50/130, 20/130, 30/130, 30/130 */
#define TOLERANCE (DRAWS / 100)

/* Same weights as the config default (fast=50,slow=20,bimodal=30,api=30). */
static const unsigned int DEFAULT_WEIGHTS[ROUTE_COUNT] = {
    [ROUTE_FAST] = 50, [ROUTE_SLOW] = 20, [ROUTE_BIMODAL] = 30, [ROUTE_API] = 30};

void setUp(void) {
}
void tearDown(void) {
}

/* Same seed must replay the exact same route sequence (replicable runs). */
void test_route_mix_same_seed_gives_same_sequence(void) {
    unsigned int a = 42, b = 42;
    for (int i = 0; i < 1000; i++) {
        TEST_ASSERT_EQUAL_INT_MESSAGE((int)route_mix(DEFAULT_WEIGHTS, &a),
                                      (int)route_mix(DEFAULT_WEIGHTS, &b), "diverged");
    }
}

/* Different seeds should not produce the same stream. */
void test_route_mix_different_seeds_give_different_sequences(void) {
    unsigned int a = 1, b = 2;
    int          differences = 0;
    for (int i = 0; i < 100; i++) {
        if (route_mix(DEFAULT_WEIGHTS, &a) != route_mix(DEFAULT_WEIGHTS, &b)) {
            differences++;
        }
    }
    TEST_ASSERT_GREATER_THAN_INT(0, differences);
}

/* Each worker owns its state: interleaving calls on two states must not
 * change what either state produces compared to running it alone. */
void test_route_mix_states_are_independent(void) {
    unsigned int solo_a = 7, solo_b = 99;
    int          expected_a[200], expected_b[200];
    for (int i = 0; i < 200; i++) {
        expected_a[i] = (int)route_mix(DEFAULT_WEIGHTS, &solo_a);
    }
    for (int i = 0; i < 200; i++) {
        expected_b[i] = (int)route_mix(DEFAULT_WEIGHTS, &solo_b);
    }

    unsigned int a = 7, b = 99;
    for (int i = 0; i < 200; i++) {
        TEST_ASSERT_EQUAL_INT(expected_a[i], (int)route_mix(DEFAULT_WEIGHTS, &a));
        TEST_ASSERT_EQUAL_INT(expected_b[i], (int)route_mix(DEFAULT_WEIGHTS, &b));
    }
}

/* Routes with weight 0 (ROUTE_DB) and the error sentinel must never appear,
 * and every id must be inside the valid range. */
void test_route_mix_only_returns_weighted_routes(void) {
    unsigned int state = 12345;
    for (int i = 0; i < DRAWS; i++) {
        int r = (int)route_mix(DEFAULT_WEIGHTS, &state);
        TEST_ASSERT_TRUE(r >= 0 && r < ROUTE_COUNT);
        TEST_ASSERT_NOT_EQUAL((int)ROUTE_DB, r);
        TEST_ASSERT_NOT_EQUAL((int)ROUTE_UNKNOWN, r);
    }
}

/* Observed distribution should match the documented 50/20/30/30 weights. */
void test_route_mix_distribution_matches_weights(void) {
    int counts[ROUTE_COUNT];
    memset(counts, 0, sizeof counts);
    unsigned int state = 2026;
    for (int i = 0; i < DRAWS; i++) {
        counts[route_mix(DEFAULT_WEIGHTS, &state)]++;
    }
    TEST_ASSERT_INT_WITHIN(TOLERANCE, DRAWS * 50 / 130, counts[ROUTE_FAST]);
    TEST_ASSERT_INT_WITHIN(TOLERANCE, DRAWS * 20 / 130, counts[ROUTE_SLOW]);
    TEST_ASSERT_INT_WITHIN(TOLERANCE, DRAWS * 30 / 130, counts[ROUTE_BIMODAL]);
    TEST_ASSERT_INT_WITHIN(TOLERANCE, DRAWS * 30 / 130, counts[ROUTE_API]);
}

/* Edge seeds (0 and UINT_MAX) must still yield valid routes. */
void test_route_mix_edge_seeds_still_valid(void) {
    unsigned int seeds[] = {0, UINT_MAX};
    for (int s = 0; s < 2; s++) {
        unsigned int state = seeds[s];
        for (int i = 0; i < 1000; i++) {
            int r = (int)route_mix(DEFAULT_WEIGHTS, &state);
            TEST_ASSERT_TRUE(r >= 0 && r < ROUTE_COUNT);
            TEST_ASSERT_NOT_EQUAL((int)ROUTE_DB, r);
        }
    }
}

/* Custom weights are followed: a 3:1 split over /slow and /api, nothing else. */
void test_route_mix_custom_weights_followed(void) {
    const unsigned int weights[ROUTE_COUNT] = {[ROUTE_SLOW] = 3, [ROUTE_API] = 1};
    int                counts[ROUTE_COUNT];
    memset(counts, 0, sizeof counts);
    unsigned int state = 2026;
    for (int i = 0; i < DRAWS; i++) {
        int r = (int)route_mix(weights, &state);
        TEST_ASSERT_TRUE(r >= 0 && r < ROUTE_COUNT);
        counts[r]++;
    }
    TEST_ASSERT_INT_WITHIN(TOLERANCE, DRAWS * 3 / 4, counts[ROUTE_SLOW]);
    TEST_ASSERT_INT_WITHIN(TOLERANCE, DRAWS * 1 / 4, counts[ROUTE_API]);
    TEST_ASSERT_EQUAL_INT(0, counts[ROUTE_FAST]);
    TEST_ASSERT_EQUAL_INT(0, counts[ROUTE_BIMODAL]);
    TEST_ASSERT_EQUAL_INT(0, counts[ROUTE_DB]);
}

/* A single nonzero weight means every draw is that route. */
void test_route_mix_single_route(void) {
    const unsigned int weights[ROUTE_COUNT] = {[ROUTE_API] = 1};
    unsigned int       state                = 7;
    for (int i = 0; i < 1000; i++) {
        TEST_ASSERT_EQUAL_INT((int)ROUTE_API, (int)route_mix(weights, &state));
    }
}

/* NULL weights, NULL state, or all-zero weights return the error sentinel. */
void test_route_mix_bad_arguments(void) {
    const unsigned int zero[ROUTE_COUNT] = {0};
    unsigned int       state             = 1;
    TEST_ASSERT_EQUAL_INT((int)ROUTE_UNKNOWN, (int)route_mix(NULL, &state));
    TEST_ASSERT_EQUAL_INT((int)ROUTE_UNKNOWN, (int)route_mix(DEFAULT_WEIGHTS, NULL));
    TEST_ASSERT_EQUAL_INT((int)ROUTE_UNKNOWN, (int)route_mix(zero, &state));
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_route_mix_same_seed_gives_same_sequence);
    RUN_TEST(test_route_mix_different_seeds_give_different_sequences);
    RUN_TEST(test_route_mix_states_are_independent);
    RUN_TEST(test_route_mix_only_returns_weighted_routes);
    RUN_TEST(test_route_mix_distribution_matches_weights);
    RUN_TEST(test_route_mix_edge_seeds_still_valid);
    RUN_TEST(test_route_mix_custom_weights_followed);
    RUN_TEST(test_route_mix_single_route);
    RUN_TEST(test_route_mix_bad_arguments);
    return UNITY_END();
}