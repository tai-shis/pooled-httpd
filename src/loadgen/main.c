#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "include/workers.h"
#include "../common/include/constants.h"
#include "../common/include/request_log.h"
#include "../common/include/config.h"
#include "../common/include/errprint.h"

#define HOST "127.0.0.1" // localhost - default loopback IP
#define DURATION_S 60    // total duration the server is active with loadgen

static struct timespec add_seconds(struct timespec ts, int sec) {
    ts.tv_sec += sec;
    return ts;
}

int main(int argc, char *argv[]) {

    config cfg;
    cfg.host = HOST;

    int p_status = config_parse(&cfg, argc, argv);

    if (p_status != SUCCESS) {
        printerr(p_status);
        exit(EXIT_FAILURE);
    }
    print_config(&cfg, stderr);

    const char *host = cfg.host ? cfg.host : HOST;

    request_log *log = initialize_request_log(cfg.log_path, !cfg.quiet);
    if (!log) {
        perror("loadgen: initialize_request_log() failed");
        exit(EXIT_FAILURE);
    }

    // every worker shares cutoff and deadline
    struct timespec run_start;
    if (clock_gettime(CLOCK_MONOTONIC, &run_start) == ERROR) {
        perror("loadgen: clock_gettime failure");
        free_request_log(log);
        exit(EXIT_FAILURE);
    }
    struct timespec cutoff   = add_seconds(run_start, WARMUP_TIME_SEC);
    struct timespec deadline = add_seconds(run_start, cfg.duration_s);

    int          connection_c = cfg.connections;
    worker_data *workers_arr  = calloc((size_t)connection_c, sizeof *workers_arr);
    pthread_t   *thread_ids   = calloc((size_t)connection_c, sizeof *thread_ids);
    if (!workers_arr || !thread_ids) {
        fprintf(stderr, "loadgen: out of memory\n");
        free(workers_arr);
        free(thread_ids);
        free_request_log(log);
        exit(EXIT_FAILURE);
    }

    int threads_started = 0;
    for (int i = 0; i < connection_c; i++) {
        // set worker data fields for thread args
        worker_data *w = &workers_arr[i];
        w->seed_state =
            cfg.seed + (unsigned int)i; // add worker worker number so results can be replicated
        w->deadline       = deadline;
        w->cutoff         = cutoff;
        w->host           = cfg.host;
        w->port           = cfg.port;
        w->rq_log         = *log;
        w->worker_idx     = i;
        w->rcv_timeout_ms = cfg.rcv_timeout_ms;
        w->snd_timeout_ms = cfg.snd_timeout_ms;
        w->route_weights  = cfg.route_weights;

        // start the thread
        int t_status = pthread_create(&thread_ids[i], NULL, worker_run, w);
        if (t_status != SUCCESS) {
            fprintf(stderr, "loadgen: pthread_create (worker %d): %s\n", i,
                    (char *)strerror(t_status));
            break;
        }

        threads_started++;
    }

    // join threads that have started to wait on them to finish
    for (int i = 0; i < threads_started; i++) {
        pthread_join(thread_ids[i], NULL);
    }

    // record all failures and successes
    int total_successes   = 0;
    int total_failures    = 0;
    int total_unavailable = 0;
    for (int i = 0; i < threads_started; i++) {
        total_successes += workers_arr[i].results.successes;
        total_failures += workers_arr[i].results.failures;
        total_unavailable += workers_arr[i].results.srvc_unavailable;
    }

    printf("loadgen: connections=%d duration_s=%d warmup_s=%d, seed=%u\n", connection_c,
           cfg.duration_s, WARMUP_TIME_SEC, cfg.seed);
    printf("loadgen: records_total=%d successes=%d failures=%d 503_unavailable=%d\n",
           total_successes + total_failures + total_unavailable, total_successes, total_failures,
           total_unavailable);

    // prepare to exit, free memory
    free(workers_arr);
    free(thread_ids);
    free_request_log(log);

    return 0;
}