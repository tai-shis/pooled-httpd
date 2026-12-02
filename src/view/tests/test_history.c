#include "unity.h"
#include "history.h"

#include <string.h>

#define FULL_SCALE 8.0

static history h;
static char    graph[GRAPH_TEXT_MAX];

void setUp(void) {
    history_clear(&h);
    memset(graph, 0, sizeof graph);
}

void tearDown(void) {
}

void test_history_get_newest_first(void) {
    history_add(&h, 1.0);
    history_add(&h, 2.0);
    history_add(&h, 3.0);

    TEST_ASSERT_EQUAL_DOUBLE(3.0, history_get(&h, 0));
    TEST_ASSERT_EQUAL_DOUBLE(2.0, history_get(&h, 1));
    TEST_ASSERT_EQUAL_DOUBLE(1.0, history_get(&h, 2));
}

void test_history_get_out_of_range(void) {
    history_add(&h, 5.0);

    TEST_ASSERT_EQUAL_DOUBLE(0.0, history_get(&h, 1));
    TEST_ASSERT_EQUAL_DOUBLE(0.0, history_get(&h, -1));
}

void test_history_add_drops_oldest_when_full(void) {
    for (int i = 0; i < HISTORY_MAX + 5; i++) {
        history_add(&h, (double)i);
    }

    TEST_ASSERT_EQUAL_INT(HISTORY_MAX, h.count);
    TEST_ASSERT_EQUAL_DOUBLE(HISTORY_MAX + 4, history_get(&h, 0));
    TEST_ASSERT_EQUAL_DOUBLE(5.0, history_get(&h, HISTORY_MAX - 1));
}

void test_history_get_max_newest_only(void) {
    history_add(&h, 9.0);
    history_add(&h, 2.0);
    history_add(&h, 4.0);

    TEST_ASSERT_EQUAL_DOUBLE(4.0, history_get_max(&h, 2));
    TEST_ASSERT_EQUAL_DOUBLE(9.0, history_get_max(&h, 3));
    TEST_ASSERT_EQUAL_DOUBLE(9.0, history_get_max(&h, HISTORY_MAX));
}

void test_history_get_max_empty(void) {
    TEST_ASSERT_EQUAL_DOUBLE(0.0, history_get_max(&h, HISTORY_MAX));
}

void test_history_format_graph_levels(void) {
    for (int i = 1; i <= 8; i++) {
        history_add(&h, (double)i);
    }
    history_format_graph(&h, 8, FULL_SCALE, graph, sizeof graph);

    TEST_ASSERT_EQUAL_STRING("▂▃▄▅▆▇██", graph);
}

void test_history_format_graph_small_value_shows(void) {
    history_add(&h, 0.01);
    history_format_graph(&h, 1, FULL_SCALE, graph, sizeof graph);

    TEST_ASSERT_EQUAL_STRING("▁", graph);
}

void test_history_format_graph_zero_is_blank(void) {
    history_add(&h, 0.0);
    history_add(&h, 8.0);
    history_format_graph(&h, 2, FULL_SCALE, graph, sizeof graph);

    TEST_ASSERT_EQUAL_STRING(" █", graph);
}

void test_history_format_graph_above_scale_is_full(void) {
    history_add(&h, 100.0);
    history_format_graph(&h, 1, FULL_SCALE, graph, sizeof graph);

    TEST_ASSERT_EQUAL_STRING("█", graph);
}

void test_history_format_graph_padded_left(void) {
    history_add(&h, 8.0);
    history_format_graph(&h, 3, FULL_SCALE, graph, sizeof graph);

    TEST_ASSERT_EQUAL_STRING("  █", graph);
}

void test_history_format_graph_zero_scale_is_blank(void) {
    history_add(&h, 3.0);
    history_format_graph(&h, 2, 0.0, graph, sizeof graph);

    TEST_ASSERT_EQUAL_STRING("  ", graph);
}

void test_history_format_graph_small_buffer(void) {
    char small[4];

    history_add(&h, 8.0);
    history_add(&h, 8.0);
    history_format_graph(&h, 2, FULL_SCALE, small, sizeof small);

    TEST_ASSERT_EQUAL_STRING("█", small);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_history_get_newest_first);
    RUN_TEST(test_history_get_out_of_range);
    RUN_TEST(test_history_add_drops_oldest_when_full);
    RUN_TEST(test_history_get_max_newest_only);
    RUN_TEST(test_history_get_max_empty);
    RUN_TEST(test_history_format_graph_levels);
    RUN_TEST(test_history_format_graph_small_value_shows);
    RUN_TEST(test_history_format_graph_zero_is_blank);
    RUN_TEST(test_history_format_graph_above_scale_is_full);
    RUN_TEST(test_history_format_graph_padded_left);
    RUN_TEST(test_history_format_graph_zero_scale_is_blank);
    RUN_TEST(test_history_format_graph_small_buffer);
    return UNITY_END();
}
