#include <unistd.h>
#include <sys/socket.h>
#include <errno.h>
#include <string.h>

#include "../common/include/constants.h"
#include "include/http_io.h"

read_status read_request(int fd, char *request_buffer, size_t buf_sz) {
    if (fd < 0 || !request_buffer || buf_sz < 2) {
        return READ_ERROR;
    }

    /**
     * This loop was assisted by some psuedo-code on this thread
     * https://stackoverflow.com/questions/77445815/efficient-ways-to-parse-an-http-request-in-c
     */
    size_t len = 0;
    errno = 0;
    while (len < buf_sz - 1) {
        ssize_t bytes_rcvd = recv(fd, request_buffer + len, buf_sz - len - 1, 0);

        if (bytes_rcvd < 0) {
            if (errno == EINTR) {
                continue; // try again
            }

            if (errno == EAGAIN) {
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

/**
 * @brief Sends response to a socket using the fd provided.
 * 
 * @param fd file descriptor of the HTTP socket to read from
 * 
 * @param response C string containing the response to send
 * 
 * @param len length of the response 
 * 
 * @return SUCCESS or ERROR. Advisable to check errno if ERROR is returned.
 */
static int send_all(int fd, const char *response, size_t len) {

    // send bytes until all of response is sent
    while (len > 0) {
        ssize_t bytes_sent = send(fd, response, len, MSG_NOSIGNAL);
        if (bytes_sent == ERROR) {
            if (errno == EINTR) {
                continue; // got blocked
            }
            return ERROR;
        }

        response += bytes_sent;
        len -= (size_t)bytes_sent;
    }

    return SUCCESS;
}

/**
 * @brief Maps the status code to the accompanying string.
 * 
 * @param code integer code of the HTTP status (e.g. 200, 404, etc...)
 * 
 * @return C string corressponding to the status code
 */
static char * status_reason(int code) {
    switch (code) {
        case 200:
            return "OK";
        case 400:
            return "Bad Request";
        case 404:
            return "Not Found";
        case 405:
            return "Method Not Allowed";
        case 408: 
            return "Request Timeout";
        case 503:
            return "Service Unavailable";
        default:       
            return "Unknown";
    }
}

int send_response(int fd, int code, char *response) {
    if (!response) {
        return ERROR;
    }

    if (strlen(response) == 0) {
        return ERROR;
    }

    size_t resp_len = strlen(response);
    char *reason_str = status_reason(code);
    char header[256];
    int head_len = 0;
    if (strcmp(reason_str, "Unknown") == 0) {
        head_len = snprintf(header,
                            sizeof(header),
                            "HTTP/1.0 %d %s\r\n"
                            "Content-Type: text/plain\r\n"
                            "Content-Length: %zu\r\n"
                            "Connection: close\r\n\r\n",
                            code, status_reason(code), resp_len);
    } else {
        head_len = snprintf(header,
                            sizeof(header),
                            "HTTP/1.0 %d %s\r\n"
                            "Content-Type: text/plain\r\n"
                            "Content-Length: %zu\r\n"
                            "Connection: close\r\n\r\n",
                            code, status_reason(code), resp_len);
    }
    
    if (head_len < 0 || (size_t)head_len >= sizeof header) {
        return ERROR;
    }
    
    // try sending the header before the response body
    int send_status = send_all(fd, header, (size_t)head_len);
    if (send_status == ERROR) {
        return ERROR;
    }

    send_status = send_all(fd, response, resp_len);
    return send_status;
}