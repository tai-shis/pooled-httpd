#include "net_io.h"
#include "constants.h"
#include <errno.h>
#include <sys/socket.h>
#include <sys/time.h>

static int set_timeout(int fd, int option, int ms) {
    struct timeval tv;
    tv.tv_sec  = ms / 1000;
    tv.tv_usec = (ms % 1000) * 1000;
    return setsockopt(fd, SOL_SOCKET, option, &tv, sizeof tv) == 0 ? 0 : -1;
}

int set_send_timeout(int fd, int ms) {
    return set_timeout(fd, SO_SNDTIMEO, ms);
}

int set_recv_timeout(int fd, int ms) {
    return set_timeout(fd, SO_RCVTIMEO, ms);
}

//making sure the client gets all the data from the server
int send_all(int fd, const void *buf, size_t len){
    const char *p = buf;
    size_t sent = 0;
    
    while (sent < len) {
        ssize_t n = send(fd, p + sent, len - sent, MSG_NOSIGNAL);
        if(n > 0){
            sent += (size_t)n;
        } else if (n < 0 && errno == EINTR) {
            continue;                 /* interrupted by a signal: retry */
        } else {
            return -1;                /* EPIPE, ECONNRESET, timeout (EAGAIN), ... */
        }
    }
    return 0;
}