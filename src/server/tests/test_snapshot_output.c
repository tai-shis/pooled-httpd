#include "unity.h"
#include "constants.h"
#include "routes.h"

#include <arpa/inet.h>
#include <fcntl.h>
#include <inttypes.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define TEST_PORT 18475
#define TEST_PORT_TEXT "18475"
#define WORKER_COUNT 4
#define WORKER_COUNT_TEXT "4"
#define REQUEST_COUNT 5
#define CONNECT_ATTEMPTS 50
#define CONNECT_RETRY_NS 20000000L       /* 50 tries 20 ms apart: up to 1 s to start listening */
#define RUN_AFTER_REQUESTS_NS 350000000L /* room for at least 3 snapshots */
#define OUTPUT_MAX 65536
#define RESPONSE_MAX 1024
#define MIN_SNAPSHOT_BLOCKS 2
#define SNAP_FIELDS 12
#define WORKER_FIELDS 9
#define ROUTE_FIELDS 8
#define NAME_MAX_TEXT 16
#define MAX_OUTPUT_LINES 4096
#define EXEC_FAILED 127

static const char *server_path;
static pid_t       server_pid;
static int         server_output_fd = -1;
static char        output[OUTPUT_MAX];

void setUp(void) {
    memset(output, 0, sizeof output);
}

void tearDown(void) {
}

static void sleep_ns(long ns) {
    struct timespec duration = {.tv_sec = ns / NS_PER_S, .tv_nsec = ns % NS_PER_S};
    nanosleep(&duration, NULL);
}

/* Runs the server with stdout on a pipe and stderr discarded, plus any extra flag */
static void start_server(const char *extra_flag) {
    int output_pipe[2];
    TEST_ASSERT_EQUAL_INT(0, pipe(output_pipe));

    server_pid = fork();
    TEST_ASSERT_NOT_EQUAL(-1, server_pid);

    if (server_pid == 0) {
        int null_fd = open("/dev/null", O_WRONLY);
        dup2(output_pipe[1], STDOUT_FILENO);
        dup2(null_fd, STDERR_FILENO);
        close(output_pipe[0]);
        close(output_pipe[1]);
        close(null_fd);
        execl(server_path, server_path, "--port", TEST_PORT_TEXT, "--threads", WORKER_COUNT_TEXT,
              extra_flag, (char *)NULL);
        _exit(EXEC_FAILED);
    }

    close(output_pipe[1]);
    server_output_fd = output_pipe[0];
}

static int connect_to_server(void) {
    struct sockaddr_in address = {0};
    address.sin_family         = AF_INET;
    address.sin_port           = htons(TEST_PORT);
    address.sin_addr.s_addr    = htonl(INADDR_LOOPBACK);

    for (int attempt = 0; attempt < CONNECT_ATTEMPTS; attempt++) {
        int fd = socket(AF_INET, SOCK_STREAM, 0);
        if (fd >= 0 && connect(fd, (struct sockaddr *)&address, sizeof address) == 0) {
            return fd;
        }
        if (fd >= 0) {
            close(fd);
        }
        sleep_ns(CONNECT_RETRY_NS);
    }
    return -1;
}

/* Returns true if the server sent any response before closing */
static bool send_request(void) {
    const char *request = "GET /fast HTTP/1.1\r\nHost: localhost\r\n\r\n";
    char        response[RESPONSE_MAX];
    size_t      received = 0;

    int fd = connect_to_server();
    if (fd < 0) {
        return false;
    }

    send(fd, request, strlen(request), 0);
    ssize_t bytes;
    while ((bytes = recv(fd, response, sizeof response, 0)) > 0) {
        received += (size_t)bytes;
    }
    close(fd);
    return received > 0;
}

/* Sends SIGTERM, collects everything the server wrote to stdout, and reaps it */
static int stop_server_and_read_output(void) {
    size_t  length = 0;
    ssize_t bytes;
    int     status = 0;

    kill(server_pid, SIGTERM);
    while (length < sizeof output - 1 &&
           (bytes = read(server_output_fd, output + length, sizeof output - 1 - length)) > 0) {
        length += (size_t)bytes;
    }
    close(server_output_fd);
    server_output_fd = -1;

    waitpid(server_pid, &status, 0);
    return status;
}

/* Splits output into lines in place. Returns how many there are. */
static int split_lines(char **lines) {
    int count = 0;
    for (char *line = output; *line != '\0' && count < MAX_OUTPUT_LINES; count++) {
        char *newline = strchr(line, '\n');
        *newline      = '\0';
        lines[count]  = line;
        line          = newline + 1;
    }
    return count;
}

/* Fails the test unless line is one snap line. Returns its reqs= value. */
static uint64_t check_snap_line(const char *line) {
    double   elapsed_s;
    double   requests_per_s;
    double   lock_wait_pct;
    uint64_t contended;
    uint64_t uncontended;
    uint64_t rejected;
    size_t   queue_count;
    uint64_t requests;
    int64_t  queue_wait_ns;
    int64_t  service_ns;
    int64_t  cpu_ns;
    int64_t  residence_ns;
    int      consumed = -1;

    int fields = sscanf(
        line,
        "snap t=%lf rps=%lf lockwait=%lf%% contended=%" SCNu64 " uncontended=%" SCNu64
        " rejected=%" SCNu64 " q=%zu reqs=%" SCNu64 " wait_ns=%" SCNd64 " svc_ns=%" SCNd64
        " cpu_ns=%" SCNd64 " res_ns=%" SCNd64 "%n",
        &elapsed_s, &requests_per_s, &lock_wait_pct, &contended, &uncontended, &rejected,
        &queue_count, &requests, &queue_wait_ns, &service_ns, &cpu_ns, &residence_ns, &consumed);

    TEST_ASSERT_EQUAL_INT_MESSAGE(SNAP_FIELDS, fields, line);
    TEST_ASSERT_EQUAL_INT_MESSAGE((int)strlen(line), consumed, line);
    return requests;
}

/* Fails the test unless line is the worker line for id. Returns its reqs= value. */
static uint64_t check_worker_line(const char *line, int id) {
    int      line_id;
    char     state;
    uint64_t requests;
    int64_t  busy_ns;
    int64_t  cpu_ns;
    char     route[NAME_MAX_TEXT];
    int64_t  since_ns;
    int64_t  lock_wait_ns;
    uint64_t contended;
    int      consumed = -1;

    /* the %15s width matches NAME_MAX_TEXT */
    int fields =
        sscanf(line,
               "worker id=%d st=%c reqs=%" SCNu64 " busy_ns=%" SCNd64 " cpu_ns=%" SCNd64
               " route=%15s since_ns=%" SCNd64 " lockwait_ns=%" SCNd64 " contended=%" SCNu64 "%n",
               &line_id, &state, &requests, &busy_ns, &cpu_ns, route, &since_ns, &lock_wait_ns,
               &contended, &consumed);

    TEST_ASSERT_EQUAL_INT_MESSAGE(WORKER_FIELDS, fields, line);
    TEST_ASSERT_EQUAL_INT_MESSAGE((int)strlen(line), consumed, line);
    TEST_ASSERT_EQUAL_INT_MESSAGE(id, line_id, line);
    TEST_ASSERT_NOT_NULL_MESSAGE(strchr("RIBL", state), line);
    return requests;
}

/* Fails the test unless line is one route line. Returns its reqs= value for /fast, else 0. */
static uint64_t check_route_line(const char *line) {
    char     name[NAME_MAX_TEXT];
    int64_t  tau_ns;
    uint64_t requests;
    int64_t  queue_wait_ns;
    int64_t  service_ns;
    int64_t  cpu_ns;
    int64_t  residence_ns;
    int64_t  error_ns;
    int      consumed = -1;

    int fields =
        sscanf(line,
               "route name=%15s tau_ns=%" SCNd64 " reqs=%" SCNu64 " wait_ns=%" SCNd64
               " svc_ns=%" SCNd64 " cpu_ns=%" SCNd64 " res_ns=%" SCNd64 " err_ns=%" SCNd64 "%n",
               name, &tau_ns, &requests, &queue_wait_ns, &service_ns, &cpu_ns, &residence_ns,
               &error_ns, &consumed);

    TEST_ASSERT_EQUAL_INT_MESSAGE(ROUTE_FIELDS, fields, line);
    TEST_ASSERT_EQUAL_INT_MESSAGE((int)strlen(line), consumed, line);
    return strcmp(name, "/fast") == 0 ? requests : 0;
}

void test_stdout_carries_config_then_snapshot_blocks(void) {
    static char *lines[MAX_OUTPUT_LINES];
    const int    block_lines = 1 + WORKER_COUNT + ROUTE_COUNT + 1; /* snap, workers, routes, end */

    start_server(NULL);
    for (int request = 0; request < REQUEST_COUNT; request++) {
        TEST_ASSERT_TRUE(send_request());
    }
    sleep_ns(RUN_AFTER_REQUESTS_NS);

    int status = stop_server_and_read_output();
    TEST_ASSERT_TRUE(WIFEXITED(status));

    size_t length = strlen(output);
    TEST_ASSERT_TRUE_MESSAGE(length > 0, "no output on stdout");
    TEST_ASSERT_EQUAL_CHAR_MESSAGE('\n', output[length - 1], "last line is incomplete");

    int line_count = split_lines(lines);
    TEST_ASSERT_EQUAL_STRING_LEN("config ", lines[0], strlen("config "));
    TEST_ASSERT_NOT_NULL(strstr(lines[0], " model=pool "));
    TEST_ASSERT_NOT_NULL(strstr(lines[0], " workers=" WORKER_COUNT_TEXT " "));

    int block_count = (line_count - 1) / block_lines;
    TEST_ASSERT_EQUAL_INT_MESSAGE(1 + block_count * block_lines, line_count,
                                  "output ends partway through a block");
    TEST_ASSERT_GREATER_OR_EQUAL_INT(MIN_SNAPSHOT_BLOCKS, block_count);

    uint64_t total_requests  = 0;
    uint64_t worker_requests = 0;
    uint64_t fast_requests   = 0;
    for (int block = 0; block < block_count; block++) {
        char **block_start = &lines[1 + block * block_lines];

        total_requests  = check_snap_line(block_start[0]);
        worker_requests = 0;
        for (int id = 0; id < WORKER_COUNT; id++) {
            worker_requests += check_worker_line(block_start[1 + id], id);
        }
        fast_requests = 0;
        for (int route = 0; route < ROUTE_COUNT; route++) {
            fast_requests += check_route_line(block_start[1 + WORKER_COUNT + route]);
        }
        TEST_ASSERT_EQUAL_STRING("end", block_start[block_lines - 1]);
    }

    /* the last block was printed after every request finished */
    TEST_ASSERT_EQUAL_UINT64(REQUEST_COUNT, total_requests);
    TEST_ASSERT_EQUAL_UINT64(REQUEST_COUNT, worker_requests);
    TEST_ASSERT_EQUAL_UINT64(REQUEST_COUNT, fast_requests);
}

void test_no_stats_leaves_stdout_empty(void) {
    start_server("--no-stats");
    TEST_ASSERT_TRUE(send_request());
    sleep_ns(RUN_AFTER_REQUESTS_NS);

    int status = stop_server_and_read_output();
    TEST_ASSERT_TRUE(WIFEXITED(status));
    TEST_ASSERT_EQUAL_STRING("", output);
}

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "usage: %s <path to server binary>\n", argv[0]);
        return 1;
    }
    server_path = argv[1];

    UNITY_BEGIN();
    RUN_TEST(test_stdout_carries_config_then_snapshot_blocks);
    RUN_TEST(test_no_stats_leaves_stdout_empty);
    return UNITY_END();
}
