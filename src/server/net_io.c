#include "net_io.h"
#include "constants.h"
#include <errno.h>
#include <sys/socket.h>
#include <sys/time.h>

//times out the request if the client is not reading fast enough, so that the server doesn't block forever
int set_send_timeout(int fd, int ms){
    struct timeval tv;
    tv.tv_sec = ms / 1000;
    tv.tv_usec = (ms % 1000) * 1000;
    return setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv) == 0 ? 0 : -1;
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