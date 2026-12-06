#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdbool.h>
#include <unistd.h>
#include "../common/include/constants.h"
#include "commonlib.h"
#include "signals.h"

#define SIGNAL_THREAD_NAME "signal"

static atomic_int g_stop    = 0;
static int        g_pipe[2] = {-1, -1};
static sigset_t   g_shutdown_signals;
static pthread_t  g_signal_thread;
static bool       g_signal_thread_started = false; /* only the main thread reads or writes it */

/**
 * @brief Waits for SIGINT or SIGTERM, then sets the stop flag and writes one byte to the pipe
 * to wake the acceptor.
 */
static void *signal_thread_main(void *arg) {
    (void)arg;
    set_thread_name(SIGNAL_THREAD_NAME);

    int signal_number;
    sigwait(&g_shutdown_signals, &signal_number);

    atomic_store(&g_stop, 1);
    char    byte    = 1;
    ssize_t ignored = write(g_pipe[1], &byte, 1);
    (void)ignored;
    return NULL;
}

void signals_close(void) {
    if (g_signal_thread_started) {
        /* If no shutdown signal arrived (the accept loop stopped on an error), this one ends
         * the thread's sigwait() */
        pthread_kill(g_signal_thread, SIGTERM);
        pthread_join(g_signal_thread, NULL);
        g_signal_thread_started = false;
    }

    for (int i = 0; i < 2; i++) {
        if (g_pipe[i] >= 0) {
            close(g_pipe[i]);
            g_pipe[i] = -1;
        }
    }
}

int signals_wake_fd(void) {
    return g_pipe[0];
}

atomic_int *signals_stop_flag(void) {
    return &g_stop;
}

int install_signals(void) {
    // create pipe
    if (pipe(g_pipe) == ERROR) {
        return ERROR;
    }

    for (int i = 0; i < 2; i++) {
        fcntl(g_pipe[i], F_SETFL, O_NONBLOCK);
        fcntl(g_pipe[i], F_SETFD, FD_CLOEXEC);
    }

    // if disconnect in middle of sending do not kill server
    struct sigaction ignore_sig = {.sa_handler = SIG_IGN};

    sigemptyset(&ignore_sig.sa_mask);
    sigaction(SIGPIPE, &ignore_sig, NULL);

    sigemptyset(&g_shutdown_signals);
    sigaddset(&g_shutdown_signals, SIGINT);
    sigaddset(&g_shutdown_signals, SIGTERM);

    if (pthread_sigmask(SIG_BLOCK, &g_shutdown_signals, NULL) != SUCCESS) {
        signals_close();
        return ERROR;
    }

    if (pthread_create(&g_signal_thread, NULL, signal_thread_main, NULL) != SUCCESS) {
        signals_close();
        return ERROR;
    }
    g_signal_thread_started = true;

    return SUCCESS;
}
