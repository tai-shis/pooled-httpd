#ifndef SIGNALS_H
#define SIGNALS_H

#include <signal.h>

/**
 * @brief Closes both ends of the pipe. Call after threads are joined.
 */
void signals_close(void);

/**
 * @brief Returns read end of the pipe
 * 
 * @return fd at the read end of the pipe
 */
int signals_wake_fd(void);

/**
 * @brief Returns the flag set by the handler
 * 
 * @return flag set by the handler 
 */
volatile sig_atomic_t *signals_stop_flag(void);


/**
 * @brief Installs signal handlers for SIGINT and SIGTERM. Call before starting 
 * any threads.
 * 
 * @return SUCCESS or ERROR
 */
int install_signals(void);

#endif