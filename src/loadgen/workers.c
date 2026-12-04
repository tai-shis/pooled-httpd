#include <stdlib.h>
#include <stdio.h>
#include <unistd.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <errno.h>

#include "include/workers.h"
#include "src/common/include/constants.h"
#include "src/common/include/commonlib.h"
#include "include/route_mix.h"

#define REQUEST_MAX 128
#define CLIENT_TIMEOUT_SEC 30
#define HEADER_MAX 64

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
 * 
 * NOTE: This function is copied from http_io.c.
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
 * @brief Helper for worker_run handler. Gets the path of the route,
 * initiates connection to server, sends a request, and receives the response.
 * 
 * @param w pointer to worker data
 * 
 * @param route route id for this request
 * 
 * @param latency_ms where to store the recorded server latency
 * 
 * @param status where to store the resulting status code returned by the server
 * 
 * @return SUCCESS or ERROR
 */
static int run_request(const worker_data *w, route_id route, double *latency_ms, int *status) {
    
    // get the path and fill a GET request buffer
    route_info *r_info = route_get(route);
    const char *path = r_info->path;
    char request[REQUEST_MAX];
    int req_len = snprintf(request, sizeof request, "GET %s HTTP/1.1\r\n\r\n", path);
    
    if (req_len < 0 || (size_t)req_len >= sizeof req_len) {
        return ERROR;
    }

    // create a socket to communicate w/ server
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        return ERROR;
    }

    // set send and receive timeouts so we don't loop forever
    struct timeval tv_rcv = {w->rcv_timeout_ms, 0};
    struct timeval tv_snd = {w->snd_timeout_ms, 0};
    if (setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv_rcv, sizeof tv_rcv) == ERROR) {
        return ERROR;
    } 

    if (setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv_snd, sizeof tv_snd) == ERROR) {
        return ERROR;
    }

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof addr);
    addr.sin_family = AF_INET;
    addr.sin_port = htons((uint16_t)w->port);

    if (inet_pton(AF_INET, w->host, &addr.sin_addr) != 1 ||
        connect(fd, (struct sockaddr *)&addr, sizeof addr) < 0) {
        close(fd);
        return ERROR;
    }

    struct timespec start, end;
    clock_gettime(CLOCK_MONOTONIC, &start);

    if (send_all(fd, request, (size_t)req_len) == ERROR) {
        close(fd);
        return ERROR;
    }

    // read until the server closes and cut everything besides
    // the first bytes for the status line
    char header[HEADER_MAX] = {0};
    size_t head_len = 0;
    char scratch[1024];
    while (1) {
        ssize_t bytes_rcvd = recv(fd, scratch, sizeof scratch, 0);
        if (bytes_rcvd < 0) {
            if (errno == EINTR) {
                continue;
            }
            close(fd);
            return ERROR;
        }
        if (bytes_rcvd) {
            break;
        }
        if (head_len < HEADER_MAX - 1) {
            size_t room = HEADER_MAX - 1 - head_len;
            size_t take = (size_t)bytes_rcvd < room ? (size_t)bytes_rcvd : room;
            memcpy(header + head_len, scratch, take);
            head_len += take;
        }
    }

    clock_gettime(CLOCK_MONOTONIC, &end);
    close(fd);

    *latency_ms = get_elapsed_ms(&start, &end);
    *status = 0;
    sscanf(header, "HTTP/%*s %d", status);
    return SUCCESS;

}

/**
 * @brief logs result of the communication w/ server by the worker into
 * the logfile
 * 
 * @param w pointer to the worker's stored data structure
 * 
 * @param route route ID used in the connection
 * 
 * @param latency_ms recorded communication latency in milliseconds
 * 
 * @param status status code returned by the server when connection closed
 * 
 */
static void log_result(const worker_data *w, route_id route,
                       double latency_ms, int status) {
    char line[256];
    int len = snprintf(line, sizeof line, "route=%s latency_ms=%.3f status=%d\n",
                       route_get(route)->path, latency_ms, status);
    
    if (len < 0 || (size_t)len >= sizeof line) {
        return;
    }

    if (w->rq_log.log_fd != NO_FILE_LOGGING) {
        write(w->rq_log.log_fd, line, (size_t)len);
    }

    if (w->rq_log.copy_to_stderr) {
        write(STDERR_FILENO, line, (size_t)len);
    }
}

void *worker_run(void *arg) {
    worker_data *w = (worker_data *)arg;

    while (1) {
        struct timespec curtime;

        // check if past deadline
        if (clock_gettime(CLOCK_MONOTONIC, &curtime) == ERROR) {
            w->results.failures++;
            break;
        }

        if (get_elapsed_ms(&curtime, &(w->deadline)) <= 0) {
            w->results.failures++;
            break;
        }
        
        // check if request in warm-up phase - based on start time
        bool in_warmup = get_elapsed_ms(&curtime, &(w->cutoff)) > 0; 
        
        route_id route = route_mix(&(w->seed_state));
        double latency_ms = 0;
        int status = 0;
        int req_status = run_request(w, route, &latency_ms, &status);

        if (in_warmup) {
            continue; // do not log since server is warming up still
        }

        if (req_status == ERROR) {
            w->results.failures++;
            break;
        }

        if (status == 200) {
            w->results.successes++;
        } else if (status == 503) {
            // 503 means we caught the server when it can't handle request
            // so not necessarily a failure
            w->results.srvc_unavailable++;
        } else {
            w->results.failures++;
        }

        // log completed requests
        log_result(w, route, latency_ms, status);
    }

    return NULL;
}