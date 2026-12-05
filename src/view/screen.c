#include "screen.h"
#include "constants.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#define CURSOR_HOME "\033[H"
#define CLEAR_TO_LINE_END "\033[K\n"
#define CLEAR_BELOW "\033[J"
#define HIDE_CURSOR "\033[?25l"
#define SHOW_CURSOR "\033[?25h"
#define BOTTOM_ROWS_KEPT 1 /* a newline on the last row would scroll the frame up */

#define ESCAPE '\033'
#define ESCAPE_FINAL_FIRST '@' /* an escape code ends at the first byte from '@' to '~' */
#define ESCAPE_FINAL_LAST '~'
#define UTF8_CONTINUATION_MASK 0xC0
#define UTF8_CONTINUATION_BITS 0x80

#define BORDER_TOP_LEFT "┌─ "
#define BORDER_TOP_RIGHT "┐"
#define BORDER_BOTTOM_LEFT "└"
#define BORDER_BOTTOM_RIGHT "┘"
#define BORDER_HORIZONTAL "─"
#define BORDER_SIDE "│"
#define BOX_TOP_FIXED_COLUMNS 5  /* "┌─ ", the space after the title, and "┐" */
#define BOX_LINE_FIXED_COLUMNS 4 /* "│ " and " │" */
#define BOX_BOTTOM_FIXED_COLUMNS 2

/* text for one row, built up piece by piece */
typedef struct {
    char   text[SCREEN_LINE_MAX];
    size_t length;
} row_text;

static void append_text(screen *s, const char *text) {
    size_t length = strlen(text);

    if (s->length + length >= sizeof s->text) {
        return;
    }
    memcpy(s->text + s->length, text, length + 1);
    s->length += length;
}

static void append_to_row(row_text *row, const char *text) {
    size_t length = strlen(text);

    if (row->length + length >= sizeof row->text) {
        return;
    }
    memcpy(row->text + row->length, text, length + 1);
    row->length += length;
}

static void append_repeated_to_row(row_text *row, const char *text, int count) {
    for (int i = 0; i < count; i++) {
        append_to_row(row, text);
    }
}

void screen_begin_with_size(screen *s, int columns, int rows) {
    s->length    = 0;
    s->text[0]   = '\0';
    s->columns   = columns > 0 ? columns : DEFAULT_COLUMNS;
    s->rows      = rows > 0 ? rows : DEFAULT_ROWS;
    s->rows_used = 0;
    append_text(s, CURSOR_HOME);
}

void screen_begin(screen *s) {
    struct winsize size;

    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &size) == ERROR) {
        screen_begin_with_size(s, DEFAULT_COLUMNS, DEFAULT_ROWS);
        return;
    }
    screen_begin_with_size(s, size.ws_col, size.ws_row);
}

int screen_get_rows_left(const screen *s) {
    int rows_left = s->rows - BOTTOM_ROWS_KEPT - s->rows_used;
    return rows_left > 0 ? rows_left : 0;
}

/* the byte length of the escape code at text, or 0 if text does not start with one */
static size_t get_escape_length(const char *text) {
    if (text[0] != ESCAPE || text[1] != '[') {
        return 0;
    }

    size_t length = 2;
    while (text[length] != '\0' &&
           (text[length] < ESCAPE_FINAL_FIRST || text[length] > ESCAPE_FINAL_LAST)) {
        length++;
    }
    return text[length] == '\0' ? length : length + 1;
}

static int is_utf8_continuation(char byte) {
    return ((unsigned char)byte & UTF8_CONTINUATION_MASK) == UTF8_CONTINUATION_BITS;
}

size_t screen_get_visible_width(const char *text) {
    size_t width = 0;
    size_t index = 0;

    while (text[index] != '\0') {
        size_t escape_length = get_escape_length(text + index);
        if (escape_length > 0) {
            index += escape_length;
            continue;
        }
        if (!is_utf8_continuation(text[index])) {
            width++;
        }
        index++;
    }
    return width;
}

/*
 * Copies the escape code or byte at text into row. Returns the bytes copied, or 0 once
 * the next character would go past max_columns or row is full.
 */
static size_t append_next_piece(row_text *row, const char *text, size_t *columns,
                                size_t max_columns) {
    size_t length = get_escape_length(text);

    if (length == 0) {
        length = 1;
        if (!is_utf8_continuation(*text) && (*columns)++ == max_columns) {
            return 0;
        }
    }
    if (row->length + length >= sizeof row->text) {
        return 0;
    }
    memcpy(row->text + row->length, text, length);
    row->length += length;
    row->text[row->length] = '\0';
    return length;
}

/* adds text to row, stopping before the character that would go past max_columns */
static void append_cut_to_row(row_text *row, const char *text, size_t max_columns) {
    size_t columns = 0;
    size_t index   = 0;
    size_t copied  = 1;

    while (text[index] != '\0' && copied > 0) {
        copied = append_next_piece(row, text + index, &columns, max_columns);
        index += copied;
    }
}

/* the row plus its escape codes must fit, or the frame would end in a cut-off code */
static int has_room_for(const screen *s, const row_text *row) {
    return s->length + row->length + strlen(COLOR_RESET) + strlen(CLEAR_TO_LINE_END) +
               strlen(CLEAR_BELOW) <
           sizeof s->text;
}

static void add_row(screen *s, const row_text *row) {
    if (screen_get_rows_left(s) == 0 || !has_room_for(s, row)) {
        return;
    }
    append_text(s, row->text);
    append_text(s, COLOR_RESET);
    append_text(s, CLEAR_TO_LINE_END);
    s->rows_used++;
}

static size_t get_columns_left(int columns, int fixed_columns) {
    return columns > fixed_columns ? (size_t)(columns - fixed_columns) : 0;
}

size_t screen_get_box_width(const screen *s) {
    return get_columns_left(s->columns, BOX_LINE_FIXED_COLUMNS);
}

void screen_add_line(screen *s, const char *format, ...) {
    char     line[SCREEN_LINE_MAX];
    row_text row = {.length = 0};
    va_list  arguments;

    va_start(arguments, format);
    vsnprintf(line, sizeof line, format, arguments);
    va_end(arguments);

    append_cut_to_row(&row, line, (size_t)s->columns);
    add_row(s, &row);
}

void screen_add_box_top(screen *s, const char *format, ...) {
    char     title[SCREEN_LINE_MAX];
    row_text row       = {.length = 0};
    size_t   title_max = get_columns_left(s->columns, BOX_TOP_FIXED_COLUMNS);
    va_list  arguments;

    va_start(arguments, format);
    vsnprintf(title, sizeof title, format, arguments);
    va_end(arguments);

    append_to_row(&row, COLOR_DIM BORDER_TOP_LEFT COLOR_RESET);
    append_cut_to_row(&row, title, title_max);
    append_to_row(&row, COLOR_RESET COLOR_DIM " ");

    size_t title_width = screen_get_visible_width(title);
    size_t shown_width = title_width < title_max ? title_width : title_max;
    append_repeated_to_row(&row, BORDER_HORIZONTAL, (int)(title_max - shown_width));
    append_to_row(&row, BORDER_TOP_RIGHT);
    add_row(s, &row);
}

void screen_add_box_line(screen *s, const char *format, ...) {
    char     line[SCREEN_LINE_MAX];
    row_text row        = {.length = 0};
    size_t   inside_max = get_columns_left(s->columns, BOX_LINE_FIXED_COLUMNS);
    va_list  arguments;

    va_start(arguments, format);
    vsnprintf(line, sizeof line, format, arguments);
    va_end(arguments);

    append_to_row(&row, COLOR_DIM BORDER_SIDE COLOR_RESET " ");
    append_cut_to_row(&row, line, inside_max);
    append_to_row(&row, COLOR_RESET);

    size_t width = screen_get_visible_width(line);
    if (width < inside_max) {
        append_repeated_to_row(&row, " ", (int)(inside_max - width));
    }
    append_to_row(&row, " " COLOR_DIM BORDER_SIDE);
    add_row(s, &row);
}

void screen_add_box_bottom(screen *s) {
    row_text row = {.length = 0};

    append_to_row(&row, COLOR_DIM BORDER_BOTTOM_LEFT);
    append_repeated_to_row(&row, BORDER_HORIZONTAL,
                           (int)get_columns_left(s->columns, BOX_BOTTOM_FIXED_COLUMNS));
    append_to_row(&row, BORDER_BOTTOM_RIGHT);
    add_row(s, &row);
}

int screen_show(screen *s) {
    append_text(s, CLEAR_BELOW);
    if (fwrite(s->text, 1, s->length, stdout) != s->length || fflush(stdout) == EOF) {
        return ERROR;
    }
    return SUCCESS;
}

void screen_hide_cursor(void) {
    fputs(HIDE_CURSOR, stdout);
    fflush(stdout);
}

void screen_show_cursor(void) {
    fputs(SHOW_CURSOR, stdout);
    fflush(stdout);
}
