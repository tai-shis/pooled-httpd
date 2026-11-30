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
    size_t hdr_len = snprintf(hdr, sizeof(hdr),
        "HTTP/1.1 %d %s\r\n"
        "Content-Length: %zu\r\n"
        "Connection: close\r\n"
        "\r\n",
        status, reason, strlen(body));

      //wip
}