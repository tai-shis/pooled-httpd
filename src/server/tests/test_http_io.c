/*
 * Unit tests for read_request() (http_io.c).
 *
 * Uses socketpair() so no real network is involved: fds[0] is the "server"
 * end that read_request reads from, fds[1] is the "client" end the tests
 * write to.
 *
 */
#include "unity.h"
#include "http_io.h"

#include <pthread.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>
#include <sys/time.h>
#include <errno.h>

#define SERVER_END 0
#define CLIENT_END 1

static int fds[2];

void setUp(void) {
    TEST_ASSERT_EQUAL_INT(0, socketpair(AF_UNIX, SOCK_STREAM, 0, fds));
}

void tearDown(void) {
    for (int i = 0; i < 2; i++) {
        if (fds[i] >= 0) close(fds[i]);
        fds[i] = -1;
    }
}

/* ------------------------------------------------------------------ */
/* Helpers                                                            */
/* ------------------------------------------------------------------ */

static void client_send(const char *s) {
    TEST_ASSERT_EQUAL_INT((int) strlen(s), (int) write(fds[CLIENT_END], s, strlen(s)));
}

static void client_close(void) {
    close(fds[CLIENT_END]);
    fds[CLIENT_END] = -1;
}

/* Receive timeout on the reading end, so a silent client can't hang the test. */
static void set_read_timeout_ms(int ms) {
    struct timeval tv = {.tv_sec = ms / 1000, .tv_usec = (ms % 1000) * 1000};
    TEST_ASSERT_EQUAL_INT(0, setsockopt(fds[SERVER_END], SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv));
}

/* Writer thread: sends part1, pauses, then sends part2. Forces two separate recv() calls. */
typedef struct {
    int         fd;
    const char *part1;
    const char *part2;
} split_args;

static void *split_writer(void *p) {
    split_args *a = p;

    ssize_t n1 = write(a->fd, a->part1, strlen(a->part1));
    fprintf(stderr, "[writer] part1: wrote %zd of %zu (errno %d)\n",
            n1, strlen(a->part1), errno);

    usleep(100 * 1000);                    // 100 ms; use your real sleep here

    ssize_t n2 = write(a->fd, a->part2, strlen(a->part2));
    fprintf(stderr, "[writer] part2: wrote %zd of %zu (errno %d)\n",
            n2, strlen(a->part2), errno);
    return NULL;
}

/* ------------------------------------------------------------------ */
/* Tests                                                              */
/* ------------------------------------------------------------------ */

void test_complete_request_returns_ok(void) {
    char buf[256];
    set_read_timeout_ms(1000);
    client_send("GET /fast HTTP/1.1\r\nHost: x\r\n\r\n");

    TEST_ASSERT_EQUAL_INT(READ_OK, read_request(fds[SERVER_END], buf, sizeof buf));
    TEST_ASSERT_EQUAL_STRING("GET /fast HTTP/1.1\r\nHost: x\r\n\r\n", buf);
}

void test_request_split_across_reads_returns_ok(void) {
    char buf[256];
    set_read_timeout_ms(2000);

    split_args args = { fds[CLIENT_END], "GET /fa", "st HTTP/1.1\r\n\r\n" };
    pthread_t t;
    TEST_ASSERT_EQUAL_INT(0, pthread_create(&t, NULL, split_writer, &args));

    /* The first recv sees only half a request, so read_request must loop. */
    read_status stat = read_request(fds[SERVER_END], buf, sizeof buf);
    printf("fd: %d\n", fds[SERVER_END]);
    printf("status: %d\n", (int)stat);
    printf("errno: %d\n", errno);
    TEST_ASSERT_EQUAL_INT(READ_OK, stat);
    TEST_ASSERT_EQUAL_STRING("GET /fast HTTP/1.1\r\n\r\n", buf);

    pthread_join(t, NULL);
}

void test_silent_client_times_out(void) {
    char buf[256];
    set_read_timeout_ms(50);                    /* client never writes anything */

    TEST_ASSERT_EQUAL_INT(READ_TIMEOUT, read_request(fds[SERVER_END], buf, sizeof buf));
}

void test_partial_request_then_silence_times_out(void) {
    char buf[256];
    set_read_timeout_ms(50);
    client_send("GET /fast HTTP/1.1\r\n");      /* no blank line, then nothing */

    TEST_ASSERT_EQUAL_INT(READ_TIMEOUT, read_request(fds[SERVER_END], buf, sizeof buf));
}

void test_client_closes_before_sending_returns_closed(void) {
    char buf[256];
    set_read_timeout_ms(1000);
    client_close();

    TEST_ASSERT_EQUAL_INT(READ_CLOSED, read_request(fds[SERVER_END], buf, sizeof buf));
}

void test_client_closes_mid_request_returns_closed(void) {
    char buf[256];
    set_read_timeout_ms(1000);
    client_send("GET /fast HTT");
    client_close();

    TEST_ASSERT_EQUAL_INT(READ_CLOSED, read_request(fds[SERVER_END], buf, sizeof buf));
}

void test_buffer_fills_without_blank_line_returns_too_long(void) {
    char buf[32];
    set_read_timeout_ms(1000);
    char junk[101];
    memset(junk, 'a', 100);
    junk[100] = '\0';
    client_send(junk);                          /* 100 bytes, no \r\n\r\n, buffer holds 31 */

    TEST_ASSERT_EQUAL_INT(READ_TOO_LONG, read_request(fds[SERVER_END], buf, sizeof buf));
    TEST_ASSERT_EQUAL_INT(31, (int) strlen(buf));   /* filled, still NUL-terminated */
}

void test_invalid_arguments_return_error(void) {
    char buf[16];

    TEST_ASSERT_EQUAL_INT(READ_ERROR, read_request(-1, buf, sizeof buf));
    TEST_ASSERT_EQUAL_INT(READ_ERROR, read_request(fds[SERVER_END], NULL, sizeof buf));
    TEST_ASSERT_EQUAL_INT(READ_ERROR, read_request(fds[SERVER_END], buf, 0));
    TEST_ASSERT_EQUAL_INT(READ_ERROR, read_request(fds[SERVER_END], buf, 1));
}

/* ------------------------------------------------------------------ */

int main(void) {
    UNITY_BEGIN();

    RUN_TEST(test_complete_request_returns_ok);
    RUN_TEST(test_request_split_across_reads_returns_ok);
    RUN_TEST(test_silent_client_times_out);
    RUN_TEST(test_partial_request_then_silence_times_out);
    RUN_TEST(test_client_closes_before_sending_returns_closed);
    RUN_TEST(test_client_closes_mid_request_returns_closed);
    RUN_TEST(test_buffer_fills_without_blank_line_returns_too_long);
    RUN_TEST(test_invalid_arguments_return_error);

    return UNITY_END();
}