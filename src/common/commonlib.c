#include "commonlib.h"

#include <errno.h>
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
    long elapsed_ns = (end->tv_sec - start->tv_sec) * NS_PER_S + (end->tv_nsec - start->tv_nsec);
    return elapsed_ns / NS_PER_MS;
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