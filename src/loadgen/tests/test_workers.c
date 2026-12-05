#define _GNU_SOURCE
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#include "unity.h"
#include "../include/workers.h"
#include "../../common/include/constants.h"
#include "../../common/include/routes.h"

/* ------------------------------------------------------------------ */
/* Mock server: single-threaded loopback server driven by the test.   */
/* ------------------------------------------------------------------ */

typedef struct {
    int         listen_fd;
    int         port;
    const char *part1; /* first chunk of the reply (may be empty) */
    size_t      part1_len;
    const char *part2; /* optional second chunk, sent after gap_us */
    size_t      part2_len;
    useconds_t  gap_us;
    bool        hold_open; /* accept + read request, never reply */
    atomic_int  stop;
    atomic_int  connections;
    atomic_int  bad_requests;
    pthread_t   thread;
    bool        running;
} mock_server;

static mock_server srv;
static int         log_fd = -1;

static const route_id WEIGHTED_ROUTES[] = {ROUTE_FAST, ROUTE_SLOW, ROUTE_BIMODAL, ROUTE_API};
#define N_WEIGHTED (sizeof WEIGHTED_ROUTES / sizeof WEIGHTED_ROUTES[0])

/* true if req is exactly "GET <path> HTTP/1.1\r\n\r\n" for a route that
 * route_mix can actually pick */
static bool is_expected_request(const char *req, size_t n) {
    for (size_t i = 0; i < N_WEIGHTED; i++) {
        char expect[256];
        int  len = snprintf(expect, sizeof expect, "GET %s HTTP/1.1\r\n\r\n",
                            route_get(WEIGHTED_ROUTES[i])->path);
        if (len > 0 && (size_t)len == n && memcmp(req, expect, n) == 0) {
            return true;
        }
    }
    return false;
}

static bool is_weighted_path(const char *path) {
    for (size_t i = 0; i < N_WEIGHTED; i++) {
        if (strcmp(path, route_get(WEIGHTED_ROUTES[i])->path) == 0) {
            return true;
        }
    }
    return false;
}

static void *server_main(void *arg) {
    mock_server *s = arg;
    while (!atomic_load(&s->stop)) {
        int c = accept(s->listen_fd, NULL, NULL); /* times out every 100ms */
        if (c < 0) {
            continue;
        }
        struct timeval tv = {1, 0};
        setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
        atomic_fetch_add(&s->connections, 1);

        char    req[512];
        ssize_t n = recv(c, req, sizeof req, 0);
        if (n <= 0 || !is_expected_request(req, (size_t)n)) {
            atomic_fetch_add(&s->bad_requests, 1);
        }

        if (s->hold_open) {
            while (!atomic_load(&s->stop)) {
                usleep(10000);
            }
        } else {
            /* Caps the worker at ~1000 connections/s so the suite does not
             * fill the kernel's conntrack table, which drops new SYNs. */
            usleep(1000);
            if (s->part1_len) {
                send(c, s->part1, s->part1_len, MSG_NOSIGNAL);
            }
            if (s->part2_len) {
                usleep(s->gap_us);
                send(c, s->part2, s->part2_len, MSG_NOSIGNAL);
            }
        }
        close(c);
    }
    return NULL;
}

static void server_start(const char *p1, const char *p2, useconds_t gap_us, bool hold_open) {
    memset(&srv, 0, sizeof srv);
    srv.part1     = p1;
    srv.part1_len = p1 ? strlen(p1) : 0;
    srv.part2     = p2;
    srv.part2_len = p2 ? strlen(p2) : 0;
    srv.gap_us    = gap_us;
    srv.hold_open = hold_open;

    srv.listen_fd = socket(AF_INET, SOCK_STREAM, 0);
    TEST_ASSERT_TRUE(srv.listen_fd >= 0);
    int one = 1;
    setsockopt(srv.listen_fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct timeval tv = {0, 100000};
    setsockopt(srv.listen_fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof addr);
    addr.sin_family      = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port        = 0; /* kernel picks a free port */
    TEST_ASSERT_EQUAL_INT(0, bind(srv.listen_fd, (struct sockaddr *)&addr, sizeof addr));
    TEST_ASSERT_EQUAL_INT(0, listen(srv.listen_fd, 128));
    socklen_t alen = sizeof addr;
    TEST_ASSERT_EQUAL_INT(0, getsockname(srv.listen_fd, (struct sockaddr *)&addr, &alen));
    srv.port = ntohs(addr.sin_port);

    TEST_ASSERT_EQUAL_INT(0, pthread_create(&srv.thread, NULL, server_main, &srv));
    srv.running = true;
}

static void server_stop(void) {
    if (!srv.running) {
        return;
    }
    atomic_store(&srv.stop, 1);
    pthread_join(srv.thread, NULL);
    close(srv.listen_fd);
    srv.running = false;
}

/* a port that nothing is listening on */
static int dead_port(void) {
    int                fd = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof addr);
    addr.sin_family      = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    bind(fd, (struct sockaddr *)&addr, sizeof addr);
    socklen_t alen = sizeof addr;
    getsockname(fd, (struct sockaddr *)&addr, &alen);
    close(fd);
    return ntohs(addr.sin_port);
}

/* ------------------------------------------------------------------ */
/* Worker helpers                                                      */
/* ------------------------------------------------------------------ */

static long now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000L + ts.tv_nsec / 1000000L;
}

static struct timespec ts_after_ms(long ms) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    long total_ns = ts.tv_nsec + (ms % 1000) * 1000000L;
    ts.tv_sec += ms / 1000 + total_ns / 1000000000L;
    ts.tv_nsec = total_ns % 1000000000L;
    if (ts.tv_nsec < 0) {
        ts.tv_nsec += 1000000000L;
        ts.tv_sec -= 1;
    }
    return ts;
}

/* Same weights as the config default (fast=50,slow=20,bimodal=30,api=30). */
static const unsigned int TEST_WEIGHTS[ROUTE_COUNT] = {
    [ROUTE_FAST] = 50, [ROUTE_SLOW] = 20, [ROUTE_BIMODAL] = 30, [ROUTE_API] = 30};

static worker_data make_worker(int port, long run_ms, long warmup_ms) {
    worker_data w;
    memset(&w, 0, sizeof w);
    w.seed_state            = 1234;
    w.deadline              = ts_after_ms(run_ms);
    w.cutoff                = ts_after_ms(warmup_ms);
    w.host                  = "127.0.0.1";
    w.port                  = port;
    w.worker_idx            = 0;
    w.rcv_timeout_ms        = 2000;
    w.snd_timeout_ms        = 2000;
    w.route_weights         = TEST_WEIGHTS;
    w.rq_log.log_fd         = log_fd;
    w.rq_log.copy_to_stderr = false;
    return w;
}

/* Runs worker_run on a thread and fails the test (instead of hanging the
 * whole suite) if it does not return within watchdog_s seconds. */
static void run_worker(worker_data *w, int watchdog_s) {
    pthread_t t;
    TEST_ASSERT_EQUAL_INT(0, pthread_create(&t, NULL, worker_run, w));
    struct timespec limit;
    clock_gettime(CLOCK_REALTIME, &limit);
    limit.tv_sec += watchdog_s;
    if (pthread_timedjoin_np(t, NULL, &limit) != 0) {
        pthread_cancel(t);
        pthread_join(t, NULL);
        TEST_FAIL_MESSAGE("worker_run did not return (hang / infinite loop)");
    }
}

/* counts '\n' in the log file; copies the first line into first (if non-NULL) */
static int read_log(char *first, size_t cap) {
    lseek(log_fd, 0, SEEK_SET);
    int     lines = 0;
    size_t  fl    = 0;
    char    buf[4096];
    ssize_t n;
    while ((n = read(log_fd, buf, sizeof buf)) > 0) {
        for (ssize_t i = 0; i < n; i++) {
            if (buf[i] == '\n') {
                lines++;
            } else if (lines == 0 && first && fl + 1 < cap) {
                first[fl++] = buf[i];
            }
        }
    }
    if (first && cap) {
        first[fl] = '\0';
    }
    return lines;
}

void setUp(void) {
    memset(&srv, 0, sizeof srv);
    char tmpl[] = "/tmp/loadgen_test_XXXXXX";
    log_fd      = mkstemp(tmpl);
    TEST_ASSERT_TRUE(log_fd >= 0);
    unlink(tmpl);
}

void tearDown(void) {
    server_stop();
    if (log_fd >= 0) {
        close(log_fd);
        log_fd = -1;
    }
}

#define OK_REPLY "HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\nok"

/* ------------------------------------------------------------------ */
/* Tests                                                               */
/* ------------------------------------------------------------------ */

/* Every request that goes out is a well-formed GET for a weighted route,
 * and every 200 reply is counted as a success exactly once. */
void test_worker_200_replies_counted_as_successes(void) {
    server_start(OK_REPLY, NULL, 0, false);
    worker_data w = make_worker(srv.port, 500, 0);
    run_worker(&w, 5);
    server_stop();

    TEST_ASSERT_GREATER_THAN_INT(0, atomic_load(&srv.connections));
    TEST_ASSERT_EQUAL_INT(0, atomic_load(&srv.bad_requests));
    TEST_ASSERT_EQUAL_INT(atomic_load(&srv.connections), w.results.successes);
    TEST_ASSERT_EQUAL_INT(0, w.results.srvc_unavailable);
}

/* Running until the deadline is the normal way for a run to end, so it must
 * not show up as a failure, and the worker must stop near the deadline. */
void test_worker_clean_run_reports_no_failures_and_stops_at_deadline(void) {
    server_start(OK_REPLY, NULL, 0, false);
    worker_data w     = make_worker(srv.port, 500, 0);
    long        start = now_ms();
    run_worker(&w, 5);
    long elapsed = now_ms() - start;
    server_stop();

    TEST_ASSERT_GREATER_OR_EQUAL_INT(500, (int)elapsed);
    TEST_ASSERT_LESS_THAN_INT(1500, (int)elapsed);
    TEST_ASSERT_EQUAL_INT(0, w.results.failures);
}

/* 503 is an expected overload signal: tracked separately, not a failure. */
void test_worker_503_counted_as_unavailable_not_failure(void) {
    server_start("HTTP/1.1 503 Service Unavailable\r\n\r\n", NULL, 0, false);
    worker_data w = make_worker(srv.port, 500, 0);
    run_worker(&w, 5);
    server_stop();

    TEST_ASSERT_GREATER_THAN_INT(0, atomic_load(&srv.connections));
    TEST_ASSERT_EQUAL_INT(atomic_load(&srv.connections), w.results.srvc_unavailable);
    TEST_ASSERT_EQUAL_INT(0, w.results.successes);
    TEST_ASSERT_EQUAL_INT(0, w.results.failures);
}

/* Any other status is a failure and the worker keeps going. */
void test_worker_other_status_counts_as_failure(void) {
    server_start("HTTP/1.1 404 Not Found\r\n\r\n", NULL, 0, false);
    worker_data w = make_worker(srv.port, 500, 0);
    run_worker(&w, 5);
    server_stop();

    TEST_ASSERT_EQUAL_INT(0, w.results.successes);
    TEST_ASSERT_EQUAL_INT(0, w.results.srvc_unavailable);
    TEST_ASSERT_GREATER_THAN_INT(1, atomic_load(&srv.connections)); /* did not stop after first */
    TEST_ASSERT_GREATER_OR_EQUAL_INT(atomic_load(&srv.connections), w.results.failures);
}

/* A reply that is not HTTP must never be mistaken for a success. */
void test_worker_non_http_reply_is_not_success(void) {
    server_start("garbage without a status line\r\n\r\n", NULL, 0, false);
    worker_data w = make_worker(srv.port, 500, 0);
    run_worker(&w, 5);
    server_stop();

    TEST_ASSERT_EQUAL_INT(0, w.results.successes);
    TEST_ASSERT_EQUAL_INT(0, w.results.srvc_unavailable);
    TEST_ASSERT_GREATER_OR_EQUAL_INT(1, w.results.failures);
}

/* Server accepts the request then closes with zero bytes sent. The read loop
 * must terminate on EOF and the result must be a failure. */
void test_worker_server_closes_without_replying(void) {
    server_start(NULL, NULL, 0, false);
    worker_data w = make_worker(srv.port, 500, 0);
    run_worker(&w, 5);
    server_stop();

    TEST_ASSERT_GREATER_THAN_INT(0, atomic_load(&srv.connections));
    TEST_ASSERT_EQUAL_INT(0, w.results.successes);
    TEST_ASSERT_GREATER_OR_EQUAL_INT(1, w.results.failures);
}

/* Status line arrives in two TCP segments ("HTTP/1.1 2" + "00 OK..."). */
void test_worker_status_line_split_across_packets(void) {
    server_start("HTTP/1.1 2", "00 OK\r\n\r\n", 50000, false);
    worker_data w = make_worker(srv.port, 700, 0);
    run_worker(&w, 6);
    server_stop();

    TEST_ASSERT_GREATER_THAN_INT(0, atomic_load(&srv.connections));
    TEST_ASSERT_EQUAL_INT(atomic_load(&srv.connections), w.results.successes);
}

/* Body much larger than both the 64-byte header buffer and the 1024-byte
 * scratch buffer: status still read correctly, nothing overflows. */
void test_worker_large_response_body(void) {
    static char big[20100];
    const char *head = "HTTP/1.1 200 OK\r\n\r\n";
    size_t      hl   = strlen(head);
    memcpy(big, head, hl);
    memset(big + hl, 'x', 20000);
    big[hl + 20000] = '\0';

    server_start(big, NULL, 0, false);
    worker_data w = make_worker(srv.port, 500, 0);
    run_worker(&w, 5);
    server_stop();

    TEST_ASSERT_GREATER_THAN_INT(0, atomic_load(&srv.connections));
    TEST_ASSERT_EQUAL_INT(atomic_load(&srv.connections), w.results.successes);
}

/* Server accepts but never answers: the socket timeouts (milliseconds) must
 * cut the request off, and the worker must give up rather than hang. */
void test_worker_gives_up_when_server_never_replies(void) {
    server_start(NULL, NULL, 0, true);
    worker_data w    = make_worker(srv.port, 2000, 0);
    w.rcv_timeout_ms = 300;
    w.snd_timeout_ms = 300;
    long start       = now_ms();
    run_worker(&w, 6);
    long elapsed = now_ms() - start;
    server_stop();

    TEST_ASSERT_LESS_THAN_INT(2500, (int)elapsed);
    TEST_ASSERT_EQUAL_INT(0, w.results.successes);
    TEST_ASSERT_GREATER_OR_EQUAL_INT(1, w.results.failures);
}

/* Nothing listening: connect fails, worker stops immediately as a failure. */
void test_worker_retries_until_deadline_when_server_unreachable(void) {
    worker_data w     = make_worker(dead_port(), 1000, 0);
    long        start = now_ms();
    run_worker(&w, 5);
    long elapsed = now_ms() - start;

    TEST_ASSERT_GREATER_OR_EQUAL_INT(1000, (int)elapsed);
    TEST_ASSERT_LESS_THAN_INT(1500, (int)elapsed);
    TEST_ASSERT_EQUAL_INT(0, w.results.successes);
    TEST_ASSERT_GREATER_OR_EQUAL_INT(10, w.results.failures);
    TEST_ASSERT_LESS_OR_EQUAL_INT(60, w.results.failures); /* ~50 at 20 ms pause */
}

/* Host that is not a valid IPv4 literal must be rejected, not crash. */
void test_worker_invalid_host_string_retries_without_crashing(void) {
    worker_data w = make_worker(80, 400, 0);
    w.host        = "not.an.ip";
    run_worker(&w, 5);

    TEST_ASSERT_EQUAL_INT(0, w.results.successes);
    TEST_ASSERT_GREATER_OR_EQUAL_INT(5, w.results.failures);
    TEST_ASSERT_LESS_OR_EQUAL_INT(25, w.results.failures); /* ~20 at 20 ms pause */
}

/* Deadline already in the past: no request may be sent at all. */
void test_worker_past_deadline_sends_nothing(void) {
    server_start(OK_REPLY, NULL, 0, false);
    worker_data w = make_worker(srv.port, -100, 0);
    run_worker(&w, 5);
    usleep(200000); /* give any stray connection time to reach the server */
    server_stop();

    TEST_ASSERT_EQUAL_INT(0, atomic_load(&srv.connections));
    TEST_ASSERT_EQUAL_INT(0, w.results.successes);
}

/* Whole run inside the warm-up window: requests are sent (server sees them)
 * but nothing is counted or logged. */
void test_worker_warmup_requests_sent_but_not_counted_or_logged(void) {
    server_start(OK_REPLY, NULL, 0, false);
    worker_data w = make_worker(srv.port, 400, 10000);
    run_worker(&w, 5);
    server_stop();

    TEST_ASSERT_GREATER_THAN_INT(0, atomic_load(&srv.connections));
    TEST_ASSERT_EQUAL_INT(0, w.results.successes);
    TEST_ASSERT_EQUAL_INT(0, w.results.srvc_unavailable);
    TEST_ASSERT_EQUAL_INT(0, read_log(NULL, 0));
}

/* Warm-up ends mid-run: only post-cutoff requests are counted and logged. */
void test_worker_only_post_warmup_requests_counted(void) {
    server_start(OK_REPLY, NULL, 0, false);
    worker_data w = make_worker(srv.port, 800, 400);
    run_worker(&w, 5);
    server_stop();

    int lines = read_log(NULL, 0);
    TEST_ASSERT_GREATER_THAN_INT(0, w.results.successes);
    TEST_ASSERT_LESS_THAN_INT(atomic_load(&srv.connections), w.results.successes);
    TEST_ASSERT_EQUAL_INT(w.results.successes, lines);
}

/* One log line per completed request, in the documented format. */
void test_worker_logs_one_well_formed_line_per_request(void) {
    server_start(OK_REPLY, NULL, 0, false);
    worker_data w = make_worker(srv.port, 500, 0);
    run_worker(&w, 5);
    server_stop();

    char first[256];
    int  lines = read_log(first, sizeof first);
    TEST_ASSERT_GREATER_THAN_INT(0, lines);
    TEST_ASSERT_EQUAL_INT(atomic_load(&srv.connections), lines);

    char   path[64];
    double latency = -1;
    int    status  = 0;
    TEST_ASSERT_EQUAL_INT(
        3, sscanf(first, "route=%63s latency_ms=%lf status=%d", path, &latency, &status));
    TEST_ASSERT_TRUE(is_weighted_path(path));
    TEST_ASSERT_TRUE(latency >= 0.0 && latency < 500.0);
    TEST_ASSERT_EQUAL_INT(200, status);
}

/* With file logging disabled the worker must still run and count results. */
void test_worker_runs_with_file_logging_disabled(void) {
    server_start(OK_REPLY, NULL, 0, false);
    worker_data w   = make_worker(srv.port, 400, 0);
    w.rq_log.log_fd = NO_FILE_LOGGING;
    run_worker(&w, 5);
    server_stop();

    TEST_ASSERT_GREATER_THAN_INT(0, w.results.successes);
    TEST_ASSERT_EQUAL_INT(0, read_log(NULL, 0));
}

int main(void) {
    signal(SIGPIPE, SIG_IGN);
    UNITY_BEGIN();
    RUN_TEST(test_worker_200_replies_counted_as_successes);
    RUN_TEST(test_worker_clean_run_reports_no_failures_and_stops_at_deadline);
    RUN_TEST(test_worker_503_counted_as_unavailable_not_failure);
    RUN_TEST(test_worker_other_status_counts_as_failure);
    RUN_TEST(test_worker_non_http_reply_is_not_success);
    RUN_TEST(test_worker_server_closes_without_replying);
    RUN_TEST(test_worker_status_line_split_across_packets);
    RUN_TEST(test_worker_large_response_body);
    RUN_TEST(test_worker_gives_up_when_server_never_replies);
    RUN_TEST(test_worker_retries_until_deadline_when_server_unreachable);
    RUN_TEST(test_worker_invalid_host_string_retries_without_crashing);
    RUN_TEST(test_worker_past_deadline_sends_nothing);
    RUN_TEST(test_worker_warmup_requests_sent_but_not_counted_or_logged);
    RUN_TEST(test_worker_only_post_warmup_requests_counted);
    RUN_TEST(test_worker_logs_one_well_formed_line_per_request);
    RUN_TEST(test_worker_runs_with_file_logging_disabled);
    return UNITY_END();
}