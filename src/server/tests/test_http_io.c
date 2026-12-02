#include "unity.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include "../../common/include/constants.h"
#include "../include/http_io.h"

/**
 * Tests for the non-static functions in http_io.c:
 *   - read_request()
 *   - send_response()
 *
 * Every test gets a fresh connected AF_UNIX socket pair:
 *   fd[0] = the "server side" fd handed to the functions under test
 *   fd[1] = the "client side" fd the test uses to feed/inspect data
 *
 * send_response() is also what exercises static send_all() and
 * status_reason(), so those are covered through the public API.
 */

static int fd[2];

void setUp(void) {
    TEST_ASSERT_EQUAL_INT(0, socketpair(AF_UNIX, SOCK_STREAM, 0, fd));
}

void tearDown(void) {
    if (fd[0] >= 0) {
        close(fd[0]);
    }
    if (fd[1] >= 0) {
        close(fd[1]);
    }
    fd[0] = fd[1] = -1;
}

/* ------------------------------------------------------------------ */
/* Helpers                                                             */
/* ------------------------------------------------------------------ */

/** Writes exactly n bytes to fd, failing the test if it can't. */
static void feed(int fd, const char *data, size_t n) {
    TEST_ASSERT_EQUAL_INT((int) n, (int) send(fd, data, n, MSG_NOSIGNAL));
}

/**
 * Reads everything currently queued on fd without blocking, NUL-terminates
 * it, and returns the number of bytes read. cap includes the NUL.
 */
static size_t drain(int fd, char *out, size_t cap) {
    size_t total = 0;
    while (total < cap - 1) {
        ssize_t n = recv(fd, out + total, cap - 1 - total, MSG_DONTWAIT);
        if (n <= 0) {
            break;
        }
        total += (size_t) n;
    }
    out[total] = '\0';
    return total;
}

/** Sends a response with `code` and checks the status line on the wire. */
static void check_status_line(int code, const char *expected_line) {
    char out[1024];
    char body[] = "body";

    TEST_ASSERT_EQUAL_INT(SUCCESS, send_response(fd[0], code, body));
    drain(fd[1], out, sizeof out);
    TEST_ASSERT_EQUAL_STRING_LEN(expected_line, out, strlen(expected_line));
}

/* read_request: argument validation */

void test_read_request_negative_fd_returns_error(void) {
    char buf[64];
    TEST_ASSERT_EQUAL_INT(READ_ERROR, read_request(-1, buf, sizeof buf));
}

void test_read_request_null_buffer_returns_error(void) {
    TEST_ASSERT_EQUAL_INT(READ_ERROR, read_request(fd[0], NULL, 64));
}

void test_read_request_buffer_size_zero_returns_error(void) {
    char buf[8];
    TEST_ASSERT_EQUAL_INT(READ_ERROR, read_request(fd[0], buf, 0));
}

void test_read_request_buffer_size_one_returns_error(void) {
    char buf[8];
    TEST_ASSERT_EQUAL_INT(READ_ERROR, read_request(fd[0], buf, 1));
}

void test_read_request_buffer_size_two_is_accepted(void) {
    /* Boundary: 2 is the smallest legal size (1 data byte + NUL). It must
     * not be rejected as invalid; this request simply cannot fit, so the
     * result is READ_TOO_LONG rather than READ_ERROR. */
    char buf[2];
    const char req[] = "A\r\n\r\n";
    feed(fd[1], req, strlen(req));

    TEST_ASSERT_EQUAL_INT(READ_TOO_LONG, read_request(fd[0], buf, sizeof buf));
}

void test_read_request_closed_fd_returns_error(void) {
    char buf[64];
    int dead = fd[0];
    close(dead);
    fd[0] = -1;

    TEST_ASSERT_EQUAL_INT(READ_ERROR, read_request(dead, buf, sizeof buf));
}

void test_read_request_non_socket_fd_returns_error(void) {
    /* recv() on a pipe fails with ENOTSOCK, which is neither EINTR nor
     * EAGAIN, so it must map to READ_ERROR. */
    char buf[64];
    int p[2];
    TEST_ASSERT_EQUAL_INT(0, pipe(p));

    read_status status = read_request(p[0], buf, sizeof buf);

    close(p[0]);
    close(p[1]);
    TEST_ASSERT_EQUAL_INT(READ_ERROR, status);
}

/* read_request: successful reads */

void test_read_request_complete_request_returns_ok_and_fills_buffer(void) {
    char buf[256];
    const char req[] = "GET /index.html HTTP/1.0\r\nHost: localhost\r\n\r\n";
    feed(fd[1], req, strlen(req));

    TEST_ASSERT_EQUAL_INT(READ_OK, read_request(fd[0], buf, sizeof buf));
    TEST_ASSERT_EQUAL_STRING(req, buf);
}

void test_read_request_request_exactly_fills_buffer_returns_ok(void) {
    /* "ab\r\n\r\n" is 6 bytes; with the NUL terminator it needs exactly 7. */
    char buf[7];
    const char req[] = "ab\r\n\r\n";
    feed(fd[1], req, strlen(req));

    TEST_ASSERT_EQUAL_INT(READ_OK, read_request(fd[0], buf, sizeof buf));
    TEST_ASSERT_EQUAL_STRING(req, buf);
}

/* read_request: input larger than the buffer */

void test_read_request_one_byte_too_small_returns_too_long(void) {
    /* Same 6-byte request as above, but the buffer is one byte smaller, so
     * the final byte of the terminator can never be stored. */
    char buf[6];
    const char req[] = "ab\r\n\r\n";
    feed(fd[1], req, strlen(req));

    TEST_ASSERT_EQUAL_INT(READ_TOO_LONG, read_request(fd[0], buf, sizeof buf));
}

void test_read_request_input_exceeds_buffer_returns_too_long(void) {
    /* 100 bytes, no terminator, peer stays open, buffer holds 15 + NUL. */
    char buf[16];
    char big[100];
    memset(big, 'A', sizeof big);
    feed(fd[1], big, sizeof big);

    TEST_ASSERT_EQUAL_INT(READ_TOO_LONG, read_request(fd[0], buf, sizeof buf));

    /* Buffer must still be a valid C string holding exactly what fit. */
    TEST_ASSERT_EQUAL_UINT(15, strlen(buf));
    TEST_ASSERT_EACH_EQUAL_CHAR('A', buf, 15);
}

void test_read_request_terminator_beyond_buffer_returns_too_long(void) {
    /* A well-formed request whose terminator lies past the end of the
     * buffer must be rejected, not reported as complete. */
    char buf[16];
    const char req[] = "GET /a/very/long/path/here HTTP/1.0\r\n\r\n";
    feed(fd[1], req, strlen(req));

    TEST_ASSERT_EQUAL_INT(READ_TOO_LONG, read_request(fd[0], buf, sizeof buf));
    TEST_ASSERT_EQUAL_UINT(15, strlen(buf));
    TEST_ASSERT_EQUAL_STRING_LEN("GET /a/very/lon", buf, 15);
}

/* read_request: peer closes the connection */

void test_read_request_peer_closed_without_data_returns_closed(void) {
    char buf[64];
    close(fd[1]);
    fd[1] = -1;

    TEST_ASSERT_EQUAL_INT(READ_CLOSED, read_request(fd[0], buf, sizeof buf));
}

void test_read_request_peer_closed_mid_request_returns_closed(void) {
    /* Partial request with no terminator, then EOF. */
    char buf[64];
    const char partial[] = "GET / HTTP/1.0\r\nHost: loc";
    feed(fd[1], partial, strlen(partial));
    close(fd[1]);
    fd[1] = -1;

    TEST_ASSERT_EQUAL_INT(READ_CLOSED, read_request(fd[0], buf, sizeof buf));
}

/* read_request: receive timeout (EAGAIN) */

/* Setting SO_RCVTIMEO on the fd makes a blocking recv() fail with
 * EAGAIN/EWOULDBLOCK once the timeout elapses with no data. */
static void set_recv_timeout_ms(int fd, long ms) {
    struct timeval tv;
    tv.tv_sec = ms / 1000;
    tv.tv_usec = (ms % 1000) * 1000;
    TEST_ASSERT_EQUAL_INT(0, setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO,
                                        &tv, sizeof tv));
}

void test_read_request_no_data_before_timeout_returns_timeout(void) {
    char buf[64];
    set_recv_timeout_ms(fd[0], 50);

    /* fd[1] stays open and silent, so recv() blocks until the timeout. */
    TEST_ASSERT_EQUAL_INT(READ_TIMEOUT, read_request(fd[0], buf, sizeof buf));
}

void test_read_request_partial_request_then_stall_returns_timeout(void) {
    /**
     * Never send the \r\n\r\n and server will keep the connection open.
     * A.K.A Slowloris attack, just doesn't actually attack anything
     * by continuously sending tons of connection requests and keeping
     * them open until thread pool is exhausted.
     */
    char buf[64];
    const char partial[] = "GET / HTTP/1.0\r\n";
    set_recv_timeout_ms(fd[0], 50);
    feed(fd[1], partial, strlen(partial));

    TEST_ASSERT_EQUAL_INT(READ_TIMEOUT, read_request(fd[0], buf, sizeof buf));
}

void test_read_request_nonblocking_fd_with_no_data_returns_timeout(void) {
    /* Same EAGAIN path reached without any timer: O_NONBLOCK-style recv. */
    char buf[64];
    struct timeval tv = {0, 1}; /* 1 us: effectively immediate */
    TEST_ASSERT_EQUAL_INT(0, setsockopt(fd[0], SOL_SOCKET, SO_RCVTIMEO,
                                        &tv, sizeof tv));

    TEST_ASSERT_EQUAL_INT(READ_TIMEOUT, read_request(fd[0], buf, sizeof buf));
}

/* send_response: argument validation                                  */

void test_send_response_empty_body_returns_error_and_sends_nothing(void) {
    char out[256];
    char empty[] = "";

    TEST_ASSERT_EQUAL_INT(ERROR, send_response(fd[0], 200, empty));
    TEST_ASSERT_EQUAL_UINT(0, drain(fd[1], out, sizeof out));
}

void test_send_response_invalid_fd_returns_error(void) {
    char body[] = "hello";
    TEST_ASSERT_EQUAL_INT(ERROR, send_response(-1, 200, body));
}

void test_send_response_peer_closed_returns_error_without_sigpipe(void) {
    /* send() uses MSG_NOSIGNAL, so a closed peer must surface as ERROR
     * (errno EPIPE) instead of killing the test process with SIGPIPE. */
    char body[] = "hello";
    close(fd[1]);
    fd[1] = -1;
    errno = 0;

    TEST_ASSERT_EQUAL_INT(ERROR, send_response(fd[0], 200, body));
    TEST_ASSERT_EQUAL_INT(EPIPE, errno);
}

/* send_response: status codes (covers status_reason()) */

void test_send_response_code_200_is_ok(void) {
    check_status_line(200, "HTTP/1.0 200 OK\r\n");
}

void test_send_response_code_400_is_bad_request(void) {
    check_status_line(400, "HTTP/1.0 400 Bad Request\r\n");
}

void test_send_response_code_404_is_not_found(void) {
    check_status_line(404, "HTTP/1.0 404 Not Found\r\n");
}

void test_send_response_code_405_is_method_not_allowed(void) {
    check_status_line(405, "HTTP/1.0 405 Method Not Allowed\r\n");
}

void test_send_response_code_408_is_request_timeout(void) {
    check_status_line(408, "HTTP/1.0 408 Request Timeout\r\n");
}

void test_send_response_code_503_is_service_unavailable(void) {
    check_status_line(503, "HTTP/1.0 503 Service Unavailable\r\n");
}

void test_send_response_unmapped_code_is_unknown(void) {
    check_status_line(418, "HTTP/1.0 Unknown\r\n");
}

/* send_response: wire format */

void test_send_response_writes_exact_header_and_body(void) {
    char out[512];
    char body[] = "hello";
    const char expected[] =
        "HTTP/1.0 200 OK\r\n"
        "Content-Type: text/plain\r\n"
        "Content-Length: 5\r\n"
        "Connection: close\r\n"
        "\r\n"
        "hello";

    TEST_ASSERT_EQUAL_INT(SUCCESS, send_response(fd[0], 200, body));
    size_t n = drain(fd[1], out, sizeof out);

    TEST_ASSERT_EQUAL_UINT(strlen(expected), n);
    TEST_ASSERT_EQUAL_STRING(expected, out);
}

void test_send_response_content_length_matches_large_body(void) {
    enum { BODY_LEN = 50000 };
    static char body[BODY_LEN + 1];
    static char out[BODY_LEN + 1024];
    memset(body, 'x', BODY_LEN);
    body[BODY_LEN] = '\0';

    TEST_ASSERT_EQUAL_INT(SUCCESS, send_response(fd[0], 200, body));
    size_t n = drain(fd[1], out, sizeof out);

    TEST_ASSERT_NOT_NULL(strstr(out, "Content-Length: 50000\r\n"));

    char *body_start = strstr(out, "\r\n\r\n");
    TEST_ASSERT_NOT_NULL(body_start);
    body_start += 4;

    /* Everything after the header is the complete, untruncated body. */
    TEST_ASSERT_EQUAL_UINT(BODY_LEN, n - (size_t) (body_start - out));
    TEST_ASSERT_EQUAL_MEMORY(body, body_start, BODY_LEN);
}

int main(void) {
    UNITY_BEGIN();

    /* read_request: argument validation */
    RUN_TEST(test_read_request_negative_fd_returns_error);
    RUN_TEST(test_read_request_null_buffer_returns_error);
    RUN_TEST(test_read_request_buffer_size_zero_returns_error);
    RUN_TEST(test_read_request_buffer_size_one_returns_error);
    RUN_TEST(test_read_request_buffer_size_two_is_accepted);
    RUN_TEST(test_read_request_closed_fd_returns_error);
    RUN_TEST(test_read_request_non_socket_fd_returns_error);

    /* read_request: successful reads */
    RUN_TEST(test_read_request_complete_request_returns_ok_and_fills_buffer);
    RUN_TEST(test_read_request_request_exactly_fills_buffer_returns_ok);

    /* read_request: oversized input */
    RUN_TEST(test_read_request_one_byte_too_small_returns_too_long);
    RUN_TEST(test_read_request_input_exceeds_buffer_returns_too_long);
    RUN_TEST(test_read_request_terminator_beyond_buffer_returns_too_long);

    /* read_request: peer closes */
    RUN_TEST(test_read_request_peer_closed_without_data_returns_closed);
    RUN_TEST(test_read_request_peer_closed_mid_request_returns_closed);

    /* read_request: timeout */
    RUN_TEST(test_read_request_no_data_before_timeout_returns_timeout);
    RUN_TEST(test_read_request_partial_request_then_stall_returns_timeout);
    RUN_TEST(test_read_request_nonblocking_fd_with_no_data_returns_timeout);

    /* send_response: argument validation / failures */
    RUN_TEST(test_send_response_empty_body_returns_error_and_sends_nothing);
    RUN_TEST(test_send_response_invalid_fd_returns_error);
    RUN_TEST(test_send_response_peer_closed_returns_error_without_sigpipe);

    /* send_response: status codes */
    RUN_TEST(test_send_response_code_200_is_ok);
    RUN_TEST(test_send_response_code_400_is_bad_request);
    RUN_TEST(test_send_response_code_404_is_not_found);
    RUN_TEST(test_send_response_code_405_is_method_not_allowed);
    RUN_TEST(test_send_response_code_408_is_request_timeout);
    RUN_TEST(test_send_response_code_503_is_service_unavailable);
    RUN_TEST(test_send_response_unmapped_code_is_unknown);

    /* send_response: wire format */
    RUN_TEST(test_send_response_writes_exact_header_and_body);
    RUN_TEST(test_send_response_content_length_matches_large_body);

    return UNITY_END();
}