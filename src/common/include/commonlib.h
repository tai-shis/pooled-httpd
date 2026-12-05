#ifndef COMMONLIB_H
#define COMMONLIB_H

#include <semaphore.h>
#include <stdint.h>
#include <time.h>

/**
 * @brief Waits on a semaphore, retrying if interrupted by a signal
 *
 * @param sem The semaphore to wait on
 */
void wait_semaphore(sem_t *sem);

/**
 * @brief Posts to a semaphore
 *
 * @param sem The semaphore to post to
 */
void post_semaphore(sem_t *sem);

/**
 * @brief Calculates the elapsed time in milliseconds between two timespecs
 *
 * @param start The starting timespec
 * @param end The ending timespec
 * @return The elapsed time in milliseconds, negative if end is before start
 */
double get_elapsed_ms(const struct timespec *start, const struct timespec *end);

/**
 * @brief Calculates the elapsed time in nanoseconds between two timespecs
 *
 * @param start The starting timespec
 * @param end The ending timespec
 * @return The elapsed time in nanoseconds, negative if end is before start
 */
int64_t get_elapsed_ns(const struct timespec *start, const struct timespec *end);

/**
 * @brief Converts a timespec to nanoseconds
 *
 * @param time The timespec to convert
 * @return The time in nanoseconds
 */
int64_t timespec_to_ns(const struct timespec *time);

/**
 * @brief Names the calling thread, as shown in /proc and debuggers. Linux limits
 * names to 15 characters, and a longer name leaves the thread unnamed.
 *
 * @param name The new name
 */
void set_thread_name(const char *name);

/**
 * @brief Sends data to a socket using the fd provided.
 *
 * @param fd file descriptor of the HTTP socket to read from
 *
 * @param response C string containing the data to send
 *
 * @param len length of the data
 *
 * @return SUCCESS or ERROR. Advisable to check errno if ERROR is returned.
 */
int send_all(int fd, const char *data, size_t len);

#endif
