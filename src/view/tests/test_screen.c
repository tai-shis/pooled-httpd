#include "unity.h"
#include "screen.h"

#include <string.h>

#define NARROW_COLUMNS 10
#define BOX_COLUMNS 20
#define SHORT_ROWS 4 /* the last row stays empty, so 3 lines fit */
#define WIDE_COLUMNS 200
#define TALL_ROWS 50
#define ROW_END COLOR_RESET "\033[K\n"

static screen frame;

void setUp(void) {
}

void tearDown(void) {
}

/* the visible width of the frame's first row */
static size_t get_first_row_width(void) {
    char  row[SCREEN_LINE_MAX];
    char *start = strstr(frame.text, "\033[H") + strlen("\033[H");
    char *end   = strstr(start, "\033[K");

    TEST_ASSERT_NOT_NULL(end);
    memcpy(row, start, (size_t)(end - start));
    row[end - start] = '\0';
    return screen_get_visible_width(row);
}

void test_screen_get_visible_width_plain(void) {
    TEST_ASSERT_EQUAL_size_t(5, screen_get_visible_width("hello"));
    TEST_ASSERT_EQUAL_size_t(0, screen_get_visible_width(""));
}

void test_screen_get_visible_width_escape_codes(void) {
    TEST_ASSERT_EQUAL_size_t(2, screen_get_visible_width(COLOR_RED "ab" COLOR_RESET));
    TEST_ASSERT_EQUAL_size_t(0, screen_get_visible_width(COLOR_BOLD COLOR_DIM));
}

void test_screen_get_visible_width_utf8(void) {
    TEST_ASSERT_EQUAL_size_t(3, screen_get_visible_width("┌─┐"));
    TEST_ASSERT_EQUAL_size_t(5, screen_get_visible_width("a · b"));
}

void test_screen_add_line_cut_at_width(void) {
    screen_begin_with_size(&frame, NARROW_COLUMNS, TALL_ROWS);
    screen_add_line(&frame, "%s", "0123456789abcdef");

    TEST_ASSERT_NOT_NULL(strstr(frame.text, "0123456789" ROW_END));
    TEST_ASSERT_NULL(strstr(frame.text, "abc"));
}

void test_screen_add_line_cut_counts_visible_columns(void) {
    screen_begin_with_size(&frame, NARROW_COLUMNS, TALL_ROWS);
    screen_add_line(&frame, COLOR_RED "─────" COLOR_RESET "─────xyz");

    TEST_ASSERT_EQUAL_size_t(NARROW_COLUMNS, get_first_row_width());
    TEST_ASSERT_NULL(strstr(frame.text, "x"));
}

void test_screen_add_line_short_line_kept(void) {
    screen_begin_with_size(&frame, WIDE_COLUMNS, TALL_ROWS);
    screen_add_line(&frame, "rps %d", 840);

    TEST_ASSERT_NOT_NULL(strstr(frame.text, "rps 840" ROW_END));
    TEST_ASSERT_EQUAL_INT(1, frame.rows_used);
}

void test_screen_add_line_past_last_row(void) {
    screen_begin_with_size(&frame, WIDE_COLUMNS, SHORT_ROWS);
    screen_add_line(&frame, "one");
    screen_add_line(&frame, "two");
    screen_add_line(&frame, "three");
    screen_add_line(&frame, "four");

    TEST_ASSERT_EQUAL_INT(3, frame.rows_used);
    TEST_ASSERT_EQUAL_INT(0, screen_get_rows_left(&frame));
    TEST_ASSERT_NULL(strstr(frame.text, "four"));
}

void test_screen_add_box_top_fills_width(void) {
    screen_begin_with_size(&frame, BOX_COLUMNS, TALL_ROWS);
    screen_add_box_top(&frame, COLOR_BOLD "title");

    TEST_ASSERT_EQUAL_size_t(BOX_COLUMNS, get_first_row_width());
    TEST_ASSERT_NOT_NULL(strstr(frame.text, "title"));
}

void test_screen_add_box_top_long_title_cut(void) {
    screen_begin_with_size(&frame, BOX_COLUMNS, TALL_ROWS);
    screen_add_box_top(&frame, "a title far too long for this box");

    TEST_ASSERT_EQUAL_size_t(BOX_COLUMNS, get_first_row_width());
}

void test_screen_add_box_line_padded_to_width(void) {
    screen_begin_with_size(&frame, BOX_COLUMNS, TALL_ROWS);
    screen_add_box_line(&frame, COLOR_GREEN "ab");

    TEST_ASSERT_EQUAL_size_t(BOX_COLUMNS, get_first_row_width());
}

void test_screen_add_box_line_long_line_cut(void) {
    screen_begin_with_size(&frame, BOX_COLUMNS, TALL_ROWS);
    screen_add_box_line(&frame, "%s", "0123456789abcdefghijklmnop");

    TEST_ASSERT_EQUAL_size_t(BOX_COLUMNS, get_first_row_width());
    TEST_ASSERT_NULL(strstr(frame.text, "q"));
}

void test_screen_add_box_bottom_fills_width(void) {
    screen_begin_with_size(&frame, BOX_COLUMNS, TALL_ROWS);
    screen_add_box_bottom(&frame);

    TEST_ASSERT_EQUAL_size_t(BOX_COLUMNS, get_first_row_width());
}

void test_screen_begin_with_size_bad_size(void) {
    screen_begin_with_size(&frame, 0, -1);

    TEST_ASSERT_EQUAL_INT(DEFAULT_COLUMNS, frame.columns);
    TEST_ASSERT_EQUAL_INT(DEFAULT_ROWS, frame.rows);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_screen_get_visible_width_plain);
    RUN_TEST(test_screen_get_visible_width_escape_codes);
    RUN_TEST(test_screen_get_visible_width_utf8);
    RUN_TEST(test_screen_add_line_cut_at_width);
    RUN_TEST(test_screen_add_line_cut_counts_visible_columns);
    RUN_TEST(test_screen_add_line_short_line_kept);
    RUN_TEST(test_screen_add_line_past_last_row);
    RUN_TEST(test_screen_add_box_top_fills_width);
    RUN_TEST(test_screen_add_box_top_long_title_cut);
    RUN_TEST(test_screen_add_box_line_padded_to_width);
    RUN_TEST(test_screen_add_box_line_long_line_cut);
    RUN_TEST(test_screen_add_box_bottom_fills_width);
    RUN_TEST(test_screen_begin_with_size_bad_size);
    return UNITY_END();
}
