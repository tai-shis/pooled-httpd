#ifndef NET_IO_H
#define NET_IO_H

#include <stddef.h>

/* Apply SO_SNDTIMEO so send() fails after `ms` milliseconds instead of
 * blocking forever on a client that has stopped reading.
 * Returns 0 on success, -1 on failure. */
int set_send_timeout(int fd, int ms);

/* Apply SO_RCVTIMEO so recv() fails after `ms` milliseconds instead of
 * blocking forever on a client that has stopped sending.
 * Returns 0 on success, -1 on failure. */
int set_receive_timeout(int fd, int ms);

/* Send a complete plain-text HTTP/1.1 response with `Connection: close`.
 * Stops early if the client has gone away. Does not close the fd. */
void send_plain_response(int fd, int status, const char *reason, const char *body);

#endif