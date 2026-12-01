#include <unistd.h>
#include <sys/socket.h>
#include <errno.h>
#include "../common/include/constants.h"
#include "include/http_io.h"

read_status read_request(int fd, char *request_buffer, size_t buf_sz) {
    if (!request_buffer || buf_sz < 2) {
        return READ_ERROR;
    }

    /**
     * This loop was assisted by some psuedo-code on this thread
     * https://stackoverflow.com/questions/77445815/efficient-ways-to-parse-an-http-request-in-c
     */
    size_t len = 0;
    while (len < buf_sz - 1) {
        ssize_t bytes_rcvd = recv(fd, request_buffer + len, buf_sz - len - 1, 0);
        
        if (bytes_rcvd < 0) {
            if (errno == EINTR) {
                continue; // try again
            }

            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                return READ_TIMEOUT; // unavailable or would block, so it timed out
            }

            return READ_ERROR;
        }

        if (bytes_rcvd == 0) {
            return READ_CLOSED;
        }

        len += (size_t) bytes_rcvd;
        request_buffer[len] = '\0';
        if (strstr(request_buffer, "\r\n\r\n")) {
            return READ_OK;
        }
    }
    
    return READ_TOO_LONG;
}

int send_response(int fd, int code, char *response) {
    if (!fd || strlen(!response) == 0) {
        return ERROR;
    }

    char header[256];
    int potential_bytes_written = snprintf()

}