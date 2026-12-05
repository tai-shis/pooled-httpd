#ifndef PARSE_H
#define PARSE_H

#include "snapshot.h"

#include <stdint.h>

#define NAME_TEXT_WIDTH 63                  /* longest route name or config word */
#define NAME_TEXT_MAX (NAME_TEXT_WIDTH + 1) /* including the NULL */

typedef enum {
    LINE_CONFIG,
    LINE_SNAP,
    LINE_WORKER,
    LINE_ROUTE,
    LINE_END,
    LINE_UNKNOWN
} line_kind;

typedef struct {
    long   pid;
    char   model[NAME_TEXT_MAX];  /* "pool" or "thread" */
    char   policy[NAME_TEXT_MAX]; /* "fifo" or "priority" */
    int    workers;
    size_t capacity;
    char   full[NAME_TEXT_MAX]; /* "block" or "reject" */
    double alpha;
    double w;
} view_config;

typedef struct {
    int      id;
    char     state;
    uint64_t requests;
    int64_t  busy_ns;
    int64_t  cpu_ns;
    char     route[NAME_TEXT_MAX]; /* "-" when not serving */
    int64_t  since_ns;
    int64_t  lock_wait_ns;
    uint64_t contended;
} view_worker;

typedef struct {
    char     name[NAME_TEXT_MAX];
    int64_t  tau_ns;
    uint64_t requests;
    int64_t  queue_wait_ns;
    int64_t  service_ns;
    int64_t  cpu_ns;
    int64_t  residence_ns;
    int64_t  error_ns;
} view_route;

/**
 * @brief Finds which kind of snapshot line this is from its first word
 *
 * @param line The line, with or without its newline
 * @return The line's kind, or LINE_UNKNOWN if the first word is not a known kind
 */
line_kind get_line_kind(const char *line);

/**
 * @brief Parses a "config" line
 *
 * @param line The line, with or without its newline
 * @param out Where to write the values
 * @return SUCCESS, or ERROR if a field is missing or malformed, or extra text follows
 */
int parse_config_line(const char *line, view_config *out);

/**
 * @brief Parses a "snap" line
 *
 * @param line The line, with or without its newline
 * @param out Where to write the values
 * @return SUCCESS, or ERROR if a field is missing or malformed, or extra text follows
 */
int parse_snap_line(const char *line, snapshot_line *out);

/**
 * @brief Parses a "worker" line
 *
 * @param line The line, with or without its newline
 * @param out Where to write the values
 * @return SUCCESS, or ERROR if a field is missing or malformed, or extra text follows
 */
int parse_worker_line(const char *line, view_worker *out);

/**
 * @brief Parses a "route" line
 *
 * @param line The line, with or without its newline
 * @param out Where to write the values
 * @return SUCCESS, or ERROR if a field is missing or malformed, or extra text follows
 */
int parse_route_line(const char *line, view_route *out);

#endif
