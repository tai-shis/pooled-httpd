#include "snapshot.h"
#include "constants.h"

#include <inttypes.h>
#include <stdio.h>

int format_snapshot_line(char *buffer, size_t size, const snapshot_line *line) {
    if (!buffer || !line || !line->worker_states) {
        return ERROR;
    }

    int length = snprintf(buffer, size,
                          "t=%.1f rps=%.0f lockwait=%.1f%% contended=%" PRIu64
                          " uncontended=%" PRIu64 " rejected=%" PRIu64 " w=%s\n",
                          line->elapsed_s, line->requests_per_s, line->lock_wait_pct,
                          line->contended, line->uncontended, line->rejected, line->worker_states);

    if (length < 0 || (size_t)length >= size) {
        return ERROR;
    }
    return length;
}
