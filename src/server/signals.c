#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include "../common/include/constants.h"
#include "signals.h"

static volatile sig_atomic_t g_stop = 0;
static int g_pipe[2]                = {-1, -1};

/**
 * @brief Handler for signal. Saves errno and restores it after
 * write 
 */
static void sig_handler(int sig_num) {
    (void)sig_num;

    int cur_errno = errno;
    g_stop        = 1;
    char byte     = 1;

    (void)write(g_pipe[1], &byte, 1);
    
    errno = cur_errno;
}

void signals_close(void) {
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

volatile sig_atomic_t *signals_stop_flag(void) {
    return &g_stop;
}

int install_signals(void) {
    // create pipe
    if (pipe(g_pipe) == ERROR) {
        return ERROR;
    } 

    for (int i = 0; i < 2; i++) {
        fcntl(g_pipe[i], F_SETFL, O_NONBLOCK);
        fcntl(g_pipe[i], F_SETFL, FD_CLOEXEC);
    }

    // set handler and clear signals
    struct sigaction action = {
        .sa_handler = sig_handler
    };
    
    sigemptyset(&action.sa_mask);
    if (sigaction(SIGINT, &action, NULL) == ERROR || sigaction(SIGTERM, &action, NULL) == ERROR) {
        signals_close();
        return ERROR;
    }

    // if disconnect in middle of sending do not kill server
    struct sigaction ignore_sig = {
        .sa_handler = SIG_IGN
    };

    sigemptyset(&ignore_sig.sa_mask);
    sigaction(SIGPIPE, &ignore_sig, NULL);

    return SUCCESS;
}