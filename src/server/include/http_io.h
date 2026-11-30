#ifndef HTTP_IO_H
#define HTTP_IO_H

#include <stdio.h>

typedef enum {
    READ_OK,
    READ_TIMEOUT, // receive timeout (EAGAIN): HTTP 408
    READ_CLOSED,
    READ_TOO_LONG,
    READ_ERROR
} read_status;

read_status read_request(int fd, char *request, size_t max_size);
//int send_response(int fd, some reponse code, reason, response body);

#endif