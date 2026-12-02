#include "unity.h"
#include "snapshot.h"
#include "constants.h"

#include <stdint.h>
#include <string.h>

#define SMALL_BUFFER 16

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
        .worker_states  = "RRIBIRRL",
    };
    return line;
}

void test_known_line_matches_expected_text(void) {
    snapshot_line line     = make_known_line();
    const char   *expected = "t=12.3 rps=840 lockwait=3.1% contended=120 uncontended=9400 "
                             "rejected=0 w=RRIBIRRL\n";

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

void test_line_too_long_for_buffer_is_an_error(void) {
    snapshot_line line = make_known_line();
    char          small[SMALL_BUFFER];

    TEST_ASSERT_EQUAL_INT(ERROR, format_snapshot_line(small, sizeof small, &line));
}

void test_null_arguments_are_an_error(void) {
    snapshot_line line = make_known_line();
    TEST_ASSERT_EQUAL_INT(ERROR, format_snapshot_line(NULL, sizeof buffer, &line));
    TEST_ASSERT_EQUAL_INT(ERROR, format_snapshot_line(buffer, sizeof buffer, NULL));

    line.worker_states = NULL;
    TEST_ASSERT_EQUAL_INT(ERROR, format_snapshot_line(buffer, sizeof buffer, &line));
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_known_line_matches_expected_text);
    RUN_TEST(test_counters_print_full_64_bit_values);
    RUN_TEST(test_line_too_long_for_buffer_is_an_error);
    RUN_TEST(test_null_arguments_are_an_error);
    return UNITY_END();
}
