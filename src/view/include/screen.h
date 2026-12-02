#ifndef SCREEN_H
#define SCREEN_H

#include <stddef.h>

#define SCREEN_TEXT_MAX 262144
#define SCREEN_LINE_MAX 4096
#define DEFAULT_COLUMNS 80 /* when stdout is not a terminal */
#define DEFAULT_ROWS 24

#define COLOR_RESET "\033[0m"
#define COLOR_BOLD "\033[1m"
#define COLOR_DIM "\033[2m"
#define COLOR_RED "\033[31m"
#define COLOR_GREEN "\033[32m"
#define COLOR_YELLOW "\033[33m"
#define COLOR_CYAN "\033[36m"
#define NO_COLOR ""

typedef struct {
    char   text[SCREEN_TEXT_MAX];
    size_t length;
    int    columns;
    int    rows;
    int    rows_used;
} screen;

/**
 * @brief Starts a new frame sized to the terminal, or to DEFAULT_COLUMNS by DEFAULT_ROWS
 * when stdout is not a terminal
 *
 * @param s The frame to start
 */
void screen_begin(screen *s);

/**
 * @brief Starts a new frame of a given size
 *
 * @param s The frame to start
 * @param columns The terminal width
 * @param rows The terminal height
 */
void screen_begin_with_size(screen *s, int columns, int rows);

/**
 * @brief Adds one line to the frame, cut at the terminal width. Lines past the last
 * row are dropped. The line may contain COLOR_* codes.
 *
 * @param s The frame
 * @param format A printf format for the line, without a newline
 */
void screen_add_line(screen *s, const char *format, ...);

/**
 * @brief Adds the top border of a box as wide as the terminal, with a title in it
 *
 * @param s The frame
 * @param format A printf format for the title. It may contain COLOR_* codes.
 */
void screen_add_box_top(screen *s, const char *format, ...);

/**
 * @brief Adds one line inside a box, cut or padded to fit between the side borders
 *
 * @param s The frame
 * @param format A printf format for the line. It may contain COLOR_* codes.
 */
void screen_add_box_line(screen *s, const char *format, ...);

/**
 * @brief Adds the bottom border of a box
 *
 * @param s The frame
 */
void screen_add_box_bottom(screen *s);

/**
 * @brief Counts the rows the frame still has room for
 *
 * @param s The frame
 * @return The number of rows left, 0 when full
 */
int screen_get_rows_left(const screen *s);

/**
 * @brief Counts the columns between a box's side borders
 *
 * @param s The frame
 * @return The number of columns, 0 when the terminal is too narrow for a box
 */
size_t screen_get_box_width(const screen *s);

/**
 * @brief Counts the terminal columns text takes up. Escape codes take none, and a UTF-8
 * character takes one.
 *
 * @param text The text to measure
 * @return The number of columns
 */
size_t screen_get_visible_width(const char *text);

/**
 * @brief Draws the frame over the previous one and clears anything below it
 *
 * @param s The frame to draw
 * @return SUCCESS, or ERROR if stdout could not be written
 */
int screen_show(screen *s);

/**
 * @brief Hides the terminal cursor so it does not flicker across redraws
 */
void screen_hide_cursor(void);

/**
 * @brief Shows the terminal cursor again
 */
void screen_show_cursor(void);

#endif
