#include "unity.h"
#include "constants.h"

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
#define MIN_SNAPSHOT_LINES 2
#define SNAPSHOT_FIELDS 7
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

/* Fails the test unless line is exactly one snapshot with one state per worker */
static double check_snapshot_line(const char *line) {
    double   elapsed_s;
    double   requests_per_s;
    double   lock_wait_pct;
    uint64_t contended;
    uint64_t uncontended;
    uint64_t rejected;
    char     worker_states[MAX_THREADS + 1];
    int      consumed = -1;

    /* the %256 width matches MAX_THREADS */
    int fields = sscanf(line,
                        "t=%lf rps=%lf lockwait=%lf%% contended=%" SCNu64 " uncontended=%" SCNu64
                        " rejected=%" SCNu64 " w=%256[RIBL]%n",
                        &elapsed_s, &requests_per_s, &lock_wait_pct, &contended, &uncontended,
                        &rejected, worker_states, &consumed);

    TEST_ASSERT_EQUAL_INT_MESSAGE(SNAPSHOT_FIELDS, fields, line);
    TEST_ASSERT_EQUAL_INT_MESSAGE((int)strlen(line), consumed, line);
    TEST_ASSERT_EQUAL_INT_MESSAGE(WORKER_COUNT, (int)strlen(worker_states), line);
    return requests_per_s;
}

void test_stdout_carries_only_snapshot_lines(void) {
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

    int  line_count          = 0;
    bool saw_served_requests = false;
    for (char *line = output; *line != '\0'; line++) {
        char *newline = strchr(line, '\n');
        *newline      = '\0';
        if (check_snapshot_line(line) > 0.0) {
            saw_served_requests = true;
        }
        line_count++;
        line = newline;
    }

    TEST_ASSERT_GREATER_OR_EQUAL_INT(MIN_SNAPSHOT_LINES, line_count);
    TEST_ASSERT_TRUE_MESSAGE(saw_served_requests, "no snapshot counted the requests sent");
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
    RUN_TEST(test_stdout_carries_only_snapshot_lines);
    RUN_TEST(test_no_stats_leaves_stdout_empty);
    return UNITY_END();
}
