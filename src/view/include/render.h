#ifndef RENDER_H
#define RENDER_H

#include "dashboard.h"
#include "screen.h"

/**
 * @brief Writes the dashboard into a frame:
 * Anything that doesn't fit in the frame is counted on a "+N more" line.
 *
 * @param d The dashboard to draw
 * @param s A frame started with screen_begin
 */
void render_dashboard(const dashboard *d, screen *s);

#endif
