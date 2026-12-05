/* Integration tests: start the server binary given as argv[1], send it real requests over
 * sockets, and stop it. The suite runs once per queue policy. */

#include "unity.h"
#include "commonlib.h"
#include "constants.h"
#include "routes.h"

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <pthread.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/wait.h>

#define SERVER_HOST "127.0.0.1"
#define SERVER_PORT 8080
#define SERVER_THREADS 2
#define SERVER_RECEIVE_TIMEOUT_MS 300
#define CLIENT_TIMEOUT_MS 2000
#define STARTUP_TIMEOUT_MS 3000
#define STARTUP_RETRY_MS 20
#define CONCURRENT_CLIENTS (8 * SERVER_THREADS)
#define OVERSIZED_PATH_LENGTH 3000
#define ARGUMENT_SIZE 16
#define REQUEST_SIZE 128
#define CLIENT_RESPONSE_SIZE 512 // only this much of a response is kept
#define MS_PER_S 1000
#define US_PER_MS 1000

// Makes a TSan build exit with this status when it reported a race
#define TSAN_OPTIONS_VALUE "exitcode=66"

static const char *server_path;
static pid_t       server_pid = -1;
static int         server_wait_status;

void setUp(void) {
}

void tearDown(void) {
}

/* Connects to the server with CLIENT_TIMEOUT_MS on every send and receive. Returns the fd, or
 * ERROR. */
static int connect_to_server(void) {
    struct sockaddr_in address = {
        .sin_family = AF_INET,
        .sin_port   = htons(SERVER_PORT),
    };
    struct timeval timeout = {
        .tv_sec  = CLIENT_TIMEOUT_MS / MS_PER_S,
        .tv_usec = (CLIENT_TIMEOUT_MS % MS_PER_S) * US_PER_MS,
    };
    inet_pton(AF_INET, SERVER_HOST, &address.sin_addr);

    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd == ERROR) {
        return ERROR;
    }
    if (setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof timeout) == ERROR ||
        setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof timeout) == ERROR ||
        connect(fd, (struct sockaddr *)&address, sizeof address) == ERROR) {
        close(fd);
        return ERROR;
    }
    return fd;
}

/* MSG_NOSIGNAL, so a server that already closed gives EPIPE instead of SIGPIPE */
static int send_request(int fd, const char *request) {
    size_t length = strlen(request);
    while (length > 0) {
        ssize_t bytes_sent = send(fd, request, length, MSG_NOSIGNAL);
        if (bytes_sent == ERROR) {
            if (errno == EINTR) {
                continue;
            }
            return ERROR;
        }
        request += bytes_sent;
        length -= (size_t)bytes_sent;
    }
    return SUCCESS;
}

/* Reads the response until the server closes, so a reset instead of a clean close is an ERROR,
 * then parses the status code from the status line. Only the start of the response is kept. */
static int read_status_code(int fd, int *status_code) {
    char   response[CLIENT_RESPONSE_SIZE];
    char   discarded[CLIENT_RESPONSE_SIZE];
    size_t length = 0;

    for (;;) {
        bool    is_response_full = length == sizeof response - 1;
        char   *destination      = is_response_full ? discarded : response + length;
        size_t  space          = is_response_full ? sizeof discarded : sizeof response - 1 - length;
        ssize_t bytes_received = recv(fd, destination, space, 0);

        if (bytes_received == ERROR) {
            if (errno == EINTR) {
                continue;
            }
            return ERROR;
        }
        if (bytes_received == 0) {
            break;
        }
        if (!is_response_full) {
            length += (size_t)bytes_received;
        }
    }

    response[length] = '\0';
    return sscanf(response, "HTTP/%*s %d", status_code) == 1 ? SUCCESS : ERROR;
}

/* Sends one raw request on a new connection and reads the response's status code. */
static int get_status_code(const char *raw_request, int *status_code) {
    int fd = connect_to_server();
    if (fd == ERROR) {
        return ERROR;
    }

    int result = send_request(fd, raw_request);
    if (result == SUCCESS) {
        result = read_status_code(fd, status_code);
    }
    close(fd);
    return result;
}

static void sleep_ms(long ms) {
    struct timespec duration = {.tv_sec = ms / MS_PER_S, .tv_nsec = (ms % MS_PER_S) * NS_PER_MS};
    nanosleep(&duration, NULL);
}

static bool is_server_listening(void) {
    int fd = connect_to_server();
    if (fd == ERROR) {
        return false;
    }
    close(fd);
    return true;
}

/* Runs in the forked child and never returns. */
static void exec_server(const char *policy) {
    char port[ARGUMENT_SIZE];
    char threads[ARGUMENT_SIZE];
    char receive_timeout[ARGUMENT_SIZE];
    snprintf(port, sizeof port, "%d", SERVER_PORT);
    snprintf(threads, sizeof threads, "%d", SERVER_THREADS);
    snprintf(receive_timeout, sizeof receive_timeout, "%d", SERVER_RECEIVE_TIMEOUT_MS);

    char *const arguments[] = {
        (char *)server_path, "--port",    port,         "--policy",
        (char *)policy,      "--threads", threads,      "--receive",
        receive_timeout,     "--quiet",   "--no-stats", NULL,
    };

    // If the test binary dies (for example, killed by make's timeout), the server goes with it
    // instead of holding the port
    prctl(PR_SET_PDEATHSIG, SIGTERM);
    setenv("TSAN_OPTIONS", TSAN_OPTIONS_VALUE, 1);
    execv(server_path, arguments);
    _exit(EXIT_FAILURE);
}

static bool has_server_exited(void) {
    return waitpid(server_pid, &server_wait_status, WNOHANG) == server_pid;
}

static int wait_for_server(void) {
    for (int waited_ms = 0; waited_ms < STARTUP_TIMEOUT_MS; waited_ms += STARTUP_RETRY_MS) {
        if (has_server_exited()) {
            return ERROR;
        }
        if (is_server_listening()) {
            return SUCCESS;
        }
        sleep_ms(STARTUP_RETRY_MS);
    }
    return ERROR;
}

static int start_server(const char *policy) {
    server_pid = fork();
    if (server_pid == ERROR) {
        return ERROR;
    }
    if (server_pid == 0) {
        exec_server(policy);
    }
    return wait_for_server();
}

static void stop_server(void) {
    kill(server_pid, SIGTERM);
    waitpid(server_pid, &server_wait_status, 0);
}

void test_every_route_returns_200(void) {
    for (route_id route = 0; route < ROUTE_COUNT; route++) {
        char request[REQUEST_SIZE];
        snprintf(request, sizeof request, "GET %s HTTP/1.1\r\n\r\n", route_get(route)->path);

        int status_code = 0;
        TEST_ASSERT_EQUAL_INT_MESSAGE(SUCCESS, get_status_code(request, &status_code),
                                      route_get(route)->path);
        TEST_ASSERT_EQUAL_INT_MESSAGE(HTTP_OK, status_code, route_get(route)->path);
    }
}

void test_unknown_path_returns_404(void) {
    int status_code = 0;
    TEST_ASSERT_EQUAL_INT(SUCCESS, get_status_code("GET /nope HTTP/1.1\r\n\r\n", &status_code));
    TEST_ASSERT_EQUAL_INT(HTTP_NOT_FOUND, status_code);
}

void test_wrong_method_returns_405(void) {
    int status_code = 0;
    TEST_ASSERT_EQUAL_INT(SUCCESS, get_status_code("POST /fast HTTP/1.1\r\n\r\n", &status_code));
    TEST_ASSERT_EQUAL_INT(HTTP_METHOD_NOT_ALLOWED, status_code);
}

void test_malformed_request_returns_400(void) {
    int status_code = 0;
    TEST_ASSERT_EQUAL_INT(SUCCESS, get_status_code("garbage\r\n\r\n", &status_code));
    TEST_ASSERT_EQUAL_INT(HTTP_BAD_REQUEST, status_code);
}

void test_oversized_request_returns_400(void) {
    char request[OVERSIZED_PATH_LENGTH + REQUEST_SIZE];
    char path[OVERSIZED_PATH_LENGTH + 1];
    memset(path, 'a', OVERSIZED_PATH_LENGTH);
    path[OVERSIZED_PATH_LENGTH] = '\0';
    snprintf(request, sizeof request, "GET /%s HTTP/1.1\r\n\r\n", path);

    int status_code = 0;
    TEST_ASSERT_EQUAL_INT(SUCCESS, get_status_code(request, &status_code));
    TEST_ASSERT_EQUAL_INT(HTTP_BAD_REQUEST, status_code);
}

void test_silent_client_returns_408(void) {
    struct timespec connected;
    struct timespec answered;

    int fd = connect_to_server();
    TEST_ASSERT_NOT_EQUAL_INT(ERROR, fd);
    clock_gettime(CLOCK_MONOTONIC, &connected);

    int status_code = 0;
    int result      = read_status_code(fd, &status_code);
    clock_gettime(CLOCK_MONOTONIC, &answered);
    close(fd);

    double waited_ms = get_elapsed_ms(&connected, &answered);
    TEST_ASSERT_EQUAL_INT(SUCCESS, result);
    TEST_ASSERT_EQUAL_INT(HTTP_REQUEST_TIMEOUT, status_code);
    TEST_ASSERT_TRUE(waited_ms >= SERVER_RECEIVE_TIMEOUT_MS);
    TEST_ASSERT_TRUE(waited_ms < CLIENT_TIMEOUT_MS);
}

/* Filled in by a client thread, checked by the main thread after the join */
typedef struct {
    int result;
    int status_code;
} client_outcome;

static void *send_sleep_route_request(void *arg) {
    client_outcome *outcome = arg;
    outcome->result         = get_status_code("GET /api HTTP/1.1\r\n\r\n", &outcome->status_code);
    return NULL;
}

void test_more_requests_than_workers_all_complete(void) {
    pthread_t      clients[CONCURRENT_CLIENTS];
    client_outcome outcomes[CONCURRENT_CLIENTS] = {0};
    int            started                      = 0;

    while (started < CONCURRENT_CLIENTS &&
           pthread_create(&clients[started], NULL, send_sleep_route_request, &outcomes[started]) ==
               0) {
        started++;
    }
    for (int i = 0; i < started; i++) {
        pthread_join(clients[i], NULL);
    }

    TEST_ASSERT_EQUAL_INT(CONCURRENT_CLIENTS, started);
    for (int i = 0; i < CONCURRENT_CLIENTS; i++) {
        TEST_ASSERT_EQUAL_INT(SUCCESS, outcomes[i].result);
        TEST_ASSERT_EQUAL_INT(HTTP_OK, outcomes[i].status_code);
    }
}

/* Under the TSan build this is the race check: a reported race makes the exit status nonzero */
void test_server_exits_cleanly(void) {
    TEST_ASSERT_TRUE(WIFEXITED(server_wait_status));
    TEST_ASSERT_EQUAL_INT(0, WEXITSTATUS(server_wait_status));
}

static int run_suite(const char *policy) {
    printf("== --policy %s\n", policy);
    if (start_server(policy) == ERROR) {
        fprintf(stderr, "server did not start with --policy %s\n", policy);
        if (!has_server_exited()) {
            stop_server();
        }
        return ERROR;
    }

    RUN_TEST(test_every_route_returns_200);
    RUN_TEST(test_unknown_path_returns_404);
    RUN_TEST(test_wrong_method_returns_405);
    RUN_TEST(test_malformed_request_returns_400);
    RUN_TEST(test_oversized_request_returns_400);
    RUN_TEST(test_silent_client_returns_408);
    RUN_TEST(test_more_requests_than_workers_all_complete);

    stop_server();
    RUN_TEST(test_server_exits_cleanly);
    return SUCCESS;
}

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "usage: %s <server binary>\n", argv[0]);
        return EXIT_FAILURE;
    }
    server_path = argv[1];

    if (is_server_listening()) {
        fprintf(stderr, "port %d is already in use, so the tests would not reach our server\n",
                SERVER_PORT);
        return EXIT_FAILURE;
    }

    const char *policies[] = {"fifo", "priority"};

    UNITY_BEGIN();
    for (size_t i = 0; i < sizeof policies / sizeof policies[0]; i++) {
        if (run_suite(policies[i]) == ERROR) {
            UNITY_END();
            return EXIT_FAILURE;
        }
    }
    return UNITY_END();
}
