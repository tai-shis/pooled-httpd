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

/**
 * @brief Reads from fd (socket file descriptor) and fills request until
 * \r\n\r\n is read, or max_size is hit.
 * 
 * @param fd file descriptor of the HTTP socket to read from
 * 
 * @param request pointer to empty buffer to fill with HTTP request from
 * the file descriptor
 * 
 * @param max_size maximum size of request buffer
 * 
 * @return read_status
 */
read_status read_request(int fd, char *request, size_t max_size);

/**
 * @brief Sends data to a socket using the fd provided.
 * 
 * @param fd file descriptor of the HTTP socket to read from
 * 
 * @param response C string containing the data to send
 * 
 * @param len length of the data 
 * 
 * @return SUCCESS or ERROR. Advisable to check errno if ERROR is returned.
 */
int send_all(int fd, const char *data, size_t len);

/**
 * @brief Sends the response to the fd (socket file descriptor) 
 * 
 * @param fd file descriptor of the HTTP socket to print response to
 * 
 * @param code HTTP response code (e.g. 200, 404, 400, etc...)
 * 
 * @param response C string containing the response body, excluding the header,
 * to write to fd. 
 * 
 * @return SUCCESS or ERROR. Advisable to check errno if ERROR is returned.
 */
int send_response(int fd, int code, char *response);

#endif