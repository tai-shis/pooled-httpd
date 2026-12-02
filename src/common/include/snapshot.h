#ifndef SNAPSHOT_H
#define SNAPSHOT_H

#include <stddef.h>
#include <stdint.h>

#define SNAPSHOT_LINE_MAX 512

typedef struct {
    double      elapsed_s;      /* t=, seconds since the stats thread started */
    double      requests_per_s; /* rps= */
    double      lock_wait_pct; /* lockwait=, percentage of thread time blocked on the queue mutex */
    uint64_t    contended;     /* contended=, cumulative */
    uint64_t    uncontended;   /* uncontended=, cumulative */
    uint64_t    rejected;      /* rejected=, cumulative 503s */
    const char *worker_states; /* w=, states of workers threads, one character per worker*/
} snapshot_line;

/**
 * @brief Writes one snapshot line, ending in a newline, into buffer
 *
 * @param buffer Where to write the line
 * @param size Size of buffer in bytes
 * @param line The values to print
 * @return The line length without the NULL, or ERROR if an argument is NULL or the
 * line does not fit in buffer
 */
int format_snapshot_line(char *buffer, size_t size, const snapshot_line *line);

#endif
