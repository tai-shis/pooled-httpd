#include "net_io.h"
#include "constants.h"
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>

static int set_timeout(int fd, int option, int ms) {
    struct timeval timeout;
    timeout.tv_sec  = ms / 1000;
    timeout.tv_usec = (ms % 1000) * 1000;
    return setsockopt(fd, SOL_SOCKET, option, &timeout, sizeof timeout) == 0 ? 0 : -1;
}

int set_send_timeout(int fd, int ms) {
    return set_timeout(fd, SO_SNDTIMEO, ms);
}

int set_receive_timeout(int fd, int ms) {
    return set_timeout(fd, SO_RCVTIMEO, ms);
}

// making sure the client gets all the data from the server
int send_all(int fd, const void *data, size_t length) {
    const char *bytes = data;
    size_t      sent  = 0;

    while (sent < length) {
        ssize_t bytes_sent = send(fd, bytes + sent, length - sent, MSG_NOSIGNAL);
        if (bytes_sent > 0) {
            sent += (size_t)bytes_sent;
        } else if (bytes_sent < 0 && errno == EINTR) {
            continue; /* interrupted by a signal: retry */
        } else {
            return -1; /* EPIPE, ECONNRESET, timeout (EAGAIN), ... */
        }
    }
    return 0;
}

void send_plain_response(int fd, int status, const char *reason, const char *body) {
    char   header[256];
    size_t body_length   = strlen(body);
    int    header_length = snprintf(header, sizeof header,
                                    "HTTP/1.1 %d %s\r\n"
                                       "Content-Type: text/plain\r\n"
                                       "Content-Length: %zu\r\n"
                                       "Connection: close\r\n\r\n",
                                    status, reason, body_length);

    if (header_length < 0 || (size_t)header_length >= sizeof header) {
        return;
    }
    if (send_all(fd, header, (size_t)header_length) < 0) {
        return;
    }
    send_all(fd, body, body_length);
}
