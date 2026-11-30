#include "pool.h"
#include "net_io.h"
#include "request.h"
#include "routes.h"
#include "constants.h"

struct pool {
    pthread_t     *threads;
    int            count;            /* threads actually started */
    queue         *q;                /* not owned */
    service_time  *svc;              /* not owned */
    int            send_timeout_ms;
};

//helper functions

static double curr_seconds(void){
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    return ts.tv_sec + ts.tv_nsec / 1e9;   
}

static void sleep_ms(long ms){
    if (ms <= 0) return;
    struct timespec req = { .tv_sec = ms / 1000, .tv_nsec = (ms % 1000) * 1000000 };
    struct timespec rem;
    while (nanosleep(&req, &rem) == -1 && errno == EINTR) {
        req = rem;
    }
}

static void drain_request(int fd){
    char junk[1024];
    while (recv(fd, junk, sizeof(junk), MSG_DONTWAIT) > 0);
}


static void send_response(int fd, int status, const char *body, const char *reason){
    char hdr[256];
    size_t blen = strlen(body);
    int hlen = snprintf(hdr, sizeof hdr,
        "HTTP/1.1 %d %s\r\n"
        "Content-Type: text/plain\r\n"
        "Content-Length: %zu\r\n"
        "Connection: close\r\n\r\n",
        status, reason, blen);

    if (hlen < 0 || (size_t)hlen >= sizeof hdr) return;
    if (send_all(fd, hdr, (size_t)hlen) < 0) return;   /* client left: stop */
    send_all(fd, body, blen);
}

//Handle one request. Always closes item.fd. 
static void serve(pool *p, queue_item item, unsigned *seed) {
    set_send_timeout(item.fd, p->send_timeout_ms);

    double start = now_seconds();
    const route_info *info = route_get(item.route);

    if (info) {
        long work = (long)info->mean_ms;
        if (info->jitter_ms > 0)
            work += (long)(rand_r(seed) % (2 * info->jitter_ms + 1))
                    - (long)info->jitter_ms;
        sleep_ms(work);

        drain_request(item.fd);
        send_response(item.fd, 200, "OK", "ok\n");
    } else {
        drain_request(item.fd);
        send_response(item.fd, 404, "Not Found", "not found\n");
    }

    close(item.fd);                  /* always, even if the send failed */

    if (info)
        service_time_update(p->svc, item.route, now_seconds() - start);
}

static void *worker_main(void *arg) {
    pool *p = arg;
    unsigned seed = (unsigned)time(NULL) ^ (unsigned)(uintptr_t)&seed;
    queue_item item;

    for (;;) {
        if (queue_pop(p->q, &item) == QUEUE_SHUTDOWN)
            return NULL;             /* shut down and drained */
        serve(p, item, &seed);
    }
}