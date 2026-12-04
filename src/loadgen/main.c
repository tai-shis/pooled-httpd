#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>

#include "include/http_io.h"
#include "include/workers.h"
#include "src/common/include/constants.h"
#include "src/common/include/request_log.h"
#include "src/common/include/config.h"
#include "src/common/include/errprint.h"

#define WARMUP_TIME_SEC 5
#define HOST "127.0.0.1" // localhost - default loopback IP
#define DURATION_S 15 // total duration the server is active with loadgen

int main(int argc, char *argv[]) {
    
    config cfg;
    cfg.host = HOST;
    cfg.duration_s = DURATION_S;

    int p_status = config_parse(&cfg, argc, argv);

    if (p_status != SUCCESS) {
        printerr(p_status);
        exit(EXIT_FAILURE);
    }
    
    

    return 0;
}