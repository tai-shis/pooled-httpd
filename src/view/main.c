#include "constants.h"
#include "dashboard.h"
#include "render.h"
#include "screen.h"
#include "snapshot.h"

#include <signal.h>
#include <stdio.h>

/*
 * Ctrl+C reaches both ./server and ./view. The view ignores it and keeps drawing while
 * the server drains, then exits when the server closes the pipe.
 */
static void ignore_interrupts(void) {
    struct sigaction action = {0};

    action.sa_handler = SIG_IGN;
    sigemptyset(&action.sa_mask);
    sigaction(SIGINT, &action, NULL);
}

static void draw(const dashboard *d) {
    static screen frame;

    screen_begin(&frame);
    render_dashboard(d, &frame);
    screen_show(&frame);
}

int main(void) {
    static dashboard d;
    char             line[SNAPSHOT_LINE_MAX];

    ignore_interrupts();
    dashboard_initialize(&d);
    screen_hide_cursor();

    while (fgets(line, sizeof line, stdin)) {
        if (dashboard_handle_line(&d, line) == TRUE) {
            draw(&d);
        }
    }

    screen_show_cursor();
    return SUCCESS;
}
