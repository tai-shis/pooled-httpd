#ifndef SIGNALS_H
#define SIGNALS_H

#include <signal.h>
#include <stdatomic.h>

/**
 * @brief Stops and joins the signal thread, then closes both ends of the pipe. Call after the
 * other threads are joined.
 */
void signals_close(void);

/**
 * @brief Returns read end of the pipe
 *
 * @return fd at the read end of the pipe
 */
int signals_wake_fd(void);

/**
 * @brief Returns the flag set by the signal thread
 *
 * @return flag set to 1 once SIGINT or SIGTERM arrives
 */
atomic_int *signals_stop_flag(void);

/**
 * @brief Blocks SIGINT and SIGTERM in the calling thread and starts a "signal" thread that
 * receives them with sigwait(). Ignores SIGPIPE. Call before starting any other thread, so
 * every thread inherits the blocked mask.
 *
 * @return SUCCESS or ERROR
 */
int install_signals(void);

#endif
