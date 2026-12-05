#include "tpr.h"
#include "commonlib.h"
#include "constants.h"
#include "routes.h"
#include "serverlib.h"

#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <time.h>

#define REQUEST_THREAD_NAME "request"

typedef struct {
    tpr       *t;
    queue_item item;
    unsigned   seed;
} tpr_request;

struct tpr {
    serve_context   context; /* initialized in tpr_start, then only read */
    _Atomic int     live_threads;
    pthread_mutex_t done_lock; /* only guards the wake-up in tpr_stop */
    pthread_cond_t  done;      /* signalled when a request thread finishes */
};

static void *request_main(void *arg) {
    tpr_request *request = arg;
    tpr         *t       = request->t;

    set_thread_name(REQUEST_THREAD_NAME);

    serve_request(&t->context, &request->item, &request->seed, NULL);

    free(request);

    pthread_mutex_lock(&t->done_lock);
    atomic_fetch_sub(&t->live_threads, 1);
    pthread_cond_broadcast(&t->done);
    pthread_mutex_unlock(&t->done_lock);
    return NULL;
}

/* A request thread must not take a shutdown signal: one delivered here would not interrupt the
 * acceptor's blocking accept(), so the server would not stop until the next connection. */
static int create_request_thread(tpr_request *request) {
    sigset_t       shutdown_signals;
    sigset_t       previous_mask;
    pthread_attr_t attributes;
    pthread_t      thread; /* unused: the thread is detached */
    int            status;

    /* Detached from birth, so there is no moment where the thread runs but is not yet detached */
    status = pthread_attr_init(&attributes);
    if (status != SUCCESS) {
        return status;
    }
    pthread_attr_setdetachstate(&attributes, PTHREAD_CREATE_DETACHED);

    sigemptyset(&shutdown_signals);
    sigaddset(&shutdown_signals, SIGINT);
    sigaddset(&shutdown_signals, SIGTERM);

    pthread_sigmask(SIG_BLOCK, &shutdown_signals, &previous_mask);
    status = pthread_create(&thread, &attributes, request_main, request);
    pthread_sigmask(SIG_SETMASK, &previous_mask, NULL);

    pthread_attr_destroy(&attributes);
    return status;
}

tpr *tpr_start(const serve_context *context) {
    if (!context || !context->service_times) {
        return NULL;
    }

    signal(SIGPIPE, SIG_IGN);

    tpr *t = calloc(1, sizeof *t);
    if (!t) {
        return NULL;
    }
    t->context = *context;

    int mutex_status = pthread_mutex_init(&t->done_lock, NULL);
    if (mutex_status != SUCCESS) {
        free(t);
        return NULL;
    }

    int cond_status = pthread_cond_init(&t->done, NULL);
    if (cond_status != SUCCESS) {
        pthread_mutex_destroy(&t->done_lock);
        free(t);
        return NULL;
    }
    return t;
}

tpr_status tpr_dispatch(tpr *t, int fd) {
    if (!t || fd < 0) {
        return TPR_FAILED;
    }

    tpr_request *request = malloc(sizeof *request);
    if (!request) {
        return TPR_FAILED;
    }
    request->t    = t;
    request->item = (queue_item){.fd = fd, .route = ROUTE_UNKNOWN, .status_code = STATUS_NOT_READ};
    request->seed = (unsigned)time(NULL) ^ (unsigned)(uintptr_t)request ^ (unsigned)fd;
    /* No queue: the request starts as soon as its thread runs, so accept is its dequeue time */
    clock_gettime(CLOCK_MONOTONIC, &request->item.accept_time);
    request->item.enqueue_time = request->item.accept_time;

    /* Counted before the thread exists, so the count cannot drop to zero while it starts and
     * tpr_stop cannot return with a request still being served */
    atomic_fetch_add(&t->live_threads, 1);
    if (create_request_thread(request) != SUCCESS) {
        atomic_fetch_sub(&t->live_threads, 1);
        free(request);
        return TPR_FAILED; /* the caller still owns fd */
    }
    return TPR_STARTED;
}

int tpr_get_live_threads(const tpr *t) {
    return t ? atomic_load(&t->live_threads) : 0;
}

void tpr_stop(tpr *t) {
    if (!t) {
        return;
    }

    pthread_mutex_lock(&t->done_lock);
    while (atomic_load(&t->live_threads) > 0) {
        pthread_cond_wait(&t->done, &t->done_lock);
    }
    pthread_mutex_unlock(&t->done_lock);

    pthread_cond_destroy(&t->done);
    pthread_mutex_destroy(&t->done_lock);
    free(t);
}
