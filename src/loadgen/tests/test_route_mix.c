#include <limits.h>
#include <string.h>

#include "unity.h"
#include "../include/route_mix.h"

#define DRAWS 130000
/* 1% of DRAWS; expected shares are 50/130, 20/130, 30/130, 30/130 */
#define TOLERANCE (DRAWS / 100)

void setUp(void) {
}
void tearDown(void) {
}

/* Same seed must replay the exact same route sequence (replicable runs). */
void test_route_mix_same_seed_gives_same_sequence(void) {
    unsigned int a = 42, b = 42;
    for (int i = 0; i < 1000; i++) {
        TEST_ASSERT_EQUAL_INT_MESSAGE((int)route_mix(&a), (int)route_mix(&b), "diverged");
    }
}

/* Different seeds should not produce the same stream. */
void test_route_mix_different_seeds_give_different_sequences(void) {
    unsigned int a = 1, b = 2;
    int          differences = 0;
    for (int i = 0; i < 100; i++) {
        if (route_mix(&a) != route_mix(&b)) {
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
        expected_a[i] = (int)route_mix(&solo_a);
    }
    for (int i = 0; i < 200; i++) {
        expected_b[i] = (int)route_mix(&solo_b);
    }

    unsigned int a = 7, b = 99;
    for (int i = 0; i < 200; i++) {
        TEST_ASSERT_EQUAL_INT(expected_a[i], (int)route_mix(&a));
        TEST_ASSERT_EQUAL_INT(expected_b[i], (int)route_mix(&b));
    }
}

/* Routes with weight 0 (ROUTE_DB) and the error sentinel must never appear,
 * and every id must be inside the valid range. */
void test_route_mix_only_returns_weighted_routes(void) {
    unsigned int state = 12345;
    for (int i = 0; i < DRAWS; i++) {
        int r = (int)route_mix(&state);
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
        counts[route_mix(&state)]++;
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
            int r = (int)route_mix(&state);
            TEST_ASSERT_TRUE(r >= 0 && r < ROUTE_COUNT);
            TEST_ASSERT_NOT_EQUAL((int)ROUTE_DB, r);
        }
    }
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_route_mix_same_seed_gives_same_sequence);
    RUN_TEST(test_route_mix_different_seeds_give_different_sequences);
    RUN_TEST(test_route_mix_states_are_independent);
    RUN_TEST(test_route_mix_only_returns_weighted_routes);
    RUN_TEST(test_route_mix_distribution_matches_weights);
    RUN_TEST(test_route_mix_edge_seeds_still_valid);
    return UNITY_END();
}