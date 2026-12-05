#include "history.h"

#include <string.h>

#define GRAPH_EMPTY " "

static const char *const graph_levels[] = {"▁", "▂", "▃", "▄", "▅", "▆", "▇", "█"};
#define GRAPH_LEVEL_COUNT ((int)(sizeof graph_levels / sizeof graph_levels[0]))

void history_clear(history *h) {
    memset(h, 0, sizeof *h);
}

void history_add(history *h, double value) {
    h->values[h->next] = value;
    h->next            = (h->next + 1) % HISTORY_MAX;
    if (h->count < HISTORY_MAX) {
        h->count++;
    }
}

double history_get(const history *h, int age) {
    if (age < 0 || age >= h->count) {
        return 0.0;
    }
    return h->values[(h->next - 1 - age + HISTORY_MAX) % HISTORY_MAX];
}

double history_get_max(const history *h, int count) {
    double max_value = 0.0;

    for (int age = 0; age < count && age < h->count; age++) {
        double value = history_get(h, age);
        if (age == 0 || value > max_value) {
            max_value = value;
        }
    }
    return max_value;
}

/* small values still show as the lowest bar, so any activity is visible */
static const char *get_graph_level(double value, double max_value) {
    if (value <= 0.0 || max_value <= 0.0) {
        return GRAPH_EMPTY;
    }

    int level = (int)(value / max_value * GRAPH_LEVEL_COUNT);
    if (level >= GRAPH_LEVEL_COUNT) {
        level = GRAPH_LEVEL_COUNT - 1;
    }
    return graph_levels[level];
}

static void append_graph_piece(char *out, size_t size, const char *piece) {
    size_t length = strlen(out);

    if (length + strlen(piece) < size) {
        memcpy(out + length, piece, strlen(piece) + 1);
    }
}

void history_format_graph(const history *h, int width, double max_value, char *out, size_t size) {
    if (size == 0) {
        return;
    }
    out[0] = '\0';
    if (width > HISTORY_MAX) {
        width = HISTORY_MAX;
    }

    for (int age = width - 1; age >= 0; age--) {
        const char *piece = GRAPH_EMPTY;
        if (age < h->count) {
            piece = get_graph_level(history_get(h, age), max_value);
        }
        append_graph_piece(out, size, piece);
    }
}
