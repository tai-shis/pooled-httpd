#ifndef NET_IO_H
#define NET_IO_H

#include <stddef.h>

/* Send exactly `len` bytes, looping over short writes and retrying on EINTR.
 * Uses MSG_NOSIGNAL so a closed peer gives EPIPE instead of SIGPIPE.
 * Returns 0 if everything was sent, -1 on any error (EPIPE, ECONNRESET,
 * send timeout). The caller should close the fd either way. */
int send_all(int fd, const void *buf, size_t len);

/* Apply SO_SNDTIMEO so send() fails after `ms` milliseconds instead of
 * blocking forever on a client that has stopped reading.
 * Returns 0 on success, -1 on failure. */
int set_send_timeout(int fd, int ms);

/* Apply SO_RCVTIMEO so recv() fails after `ms` milliseconds instead of
 * blocking forever on a client that has stopped sending.
 * Returns 0 on success, -1 on failure. */
int set_recv_timeout(int fd, int ms);

#endif