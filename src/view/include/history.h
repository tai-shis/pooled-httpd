#ifndef HISTORY_H
#define HISTORY_H

#include <stddef.h>

#define HISTORY_MAX 600     /* 60 seconds of 100 ms snapshots */
#define GRAPH_LEVEL_BYTES 3 /* each graph character is 3 bytes of UTF-8 */
#define GRAPH_TEXT_MAX (HISTORY_MAX * GRAPH_LEVEL_BYTES + 1)

/* The most recent HISTORY_MAX values of one number, oldest dropped first */
typedef struct {
    double values[HISTORY_MAX];
    int    count; /* values stored, up to HISTORY_MAX */
    int    next;  /* where the next value goes */
} history;

/**
 * @brief Empties a history
 *
 * @param h The history to empty
 */
void history_clear(history *h);

/**
 * @brief Adds a value, dropping the oldest one when full
 *
 * @param h The history
 * @param value The value to add
 */
void history_add(history *h, double value);

/**
 * @brief Gets a value by how many values were added after it
 *
 * @param h The history
 * @param age 0 for the newest value, 1 for the one before it, and so on
 * @return The value, or 0 if there is no value that old
 */
double history_get(const history *h, int age);

/**
 * @brief Finds the largest of the newest values
 *
 * @param h The history
 * @param count How many of the newest values to look at
 * @return The largest value, or 0 if the history is empty
 */
double history_get_max(const history *h, int count);

/**
 * @brief Draws the newest values as a one-row graph, oldest on the left. Each value is
 * one of ▁▂▃▄▅▆▇█ scaled against max_value, or a space if it is 0 or less. When there
 * are fewer values than width, the graph is padded on the left with spaces.
 *
 * @param h The history
 * @param width How many characters wide the graph is, at most HISTORY_MAX
 * @param max_value The value drawn as a full block
 * @param out Where to write the graph
 * @param size Size of out in bytes, at least GRAPH_TEXT_MAX for any width
 */
void history_format_graph(const history *h, int width, double max_value, char *out, size_t size);

#endif
