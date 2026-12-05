#define _GNU_SOURCE /* pthread_setname_np */
#include "commonlib.h"

#include <errno.h>
#include <pthread.h>
#include <sys/socket.h>
#include "constants.h"

void wait_semaphore(sem_t *sem) {
    while (sem_wait(sem) == ERROR && errno == EINTR) {
        continue; // retry if interrupted by signal
    }
}

void post_semaphore(sem_t *sem) {
    sem_post(sem);
}

double get_elapsed_ms(const struct timespec *start, const struct timespec *end) {
    return get_elapsed_ns(start, end) / NS_PER_MS;
}

int64_t get_elapsed_ns(const struct timespec *start, const struct timespec *end) {
    return (int64_t)(end->tv_sec - start->tv_sec) * NS_PER_S + (end->tv_nsec - start->tv_nsec);
}

int64_t timespec_to_ns(const struct timespec *time) {
    return (int64_t)time->tv_sec * NS_PER_S + time->tv_nsec;
}

void set_thread_name(const char *name) {
    pthread_setname_np(pthread_self(), name);
}

int send_all(int fd, const char *data, size_t len) {

    // send bytes until all of data is sent
    while (len > 0) {
        ssize_t bytes_sent = send(fd, data, len, MSG_NOSIGNAL);
        if (bytes_sent == ERROR) {
            if (errno == EINTR) {
                continue; // got blocked
            }
            return ERROR;
        }

        data += bytes_sent;
        len -= (size_t)bytes_sent;
    }

    return SUCCESS;
}