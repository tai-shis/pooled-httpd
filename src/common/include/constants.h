#ifndef CONSTANTS_H
#define CONSTANTS_H

#define ERROR (-1)
#define SUCCESS 0
#define TRUE 1
#define FALSE 0

// server stuff
#define PERCENT 100.0
#define NS_PER_MS 1000000.0
#define NS_PER_S 1000000000L

// MIN VALUES
#define MIN_THREADS 1
#define MIN_WAIT 1

// MAX VALUES
#define MAX_THREADS 256
#define MAX_QUEUE 256
#define PATH_MAX 4096
#define MAX_WAIT 60000
#define MAX_CONNECTIONS 1024
#define MAX_DURATION_S 3600
#define MAX_ROUTE_WEIGHT 1000
#define MAX_WEIGHTS_LENGTH 256 // longest accepted --weights value, in characters

// LOADGEN TIMING
#define WARMUP_TIME_SEC 5
#define MIN_DURATION_S (WARMUP_TIME_SEC + 1) // at least one second measured after warm-up

// ERRORS
#define INVALID_MODEL_TYPE -2 // config.c - MOdel type is invalid
#define INVALID_QUEUE_TYPE -3 // config.c - Queue type is invalid
#define THREAD_NUM_OOB -4     // config.c - Thread Request Out Of Bounds
#define QUEUE_CAP_OOB -5      // config.c - Queue Request Out Of Bounds
#define PORT_RANGE_OOB -6     // config.c - Port Range Out Of Bounds
#define ALPHA_VAL_OOB -7      // config.c - Alpha Value Out Of Bounds
#define WEIGHT_VAL_OOB -8     // config.c - Weight (w) Value Out Of Bounds
#define SEED_VAL_OOB -9       // config.c - Seed Value Out Of Bounds
#define RCV_WAIT_OOB -10      // config.c - Receive Wait Time Out Of Bounds
#define SND_WAIT_OOB -11      // config.c - Send Wait Time Out Of Bounds
#define LOGPATH_TOO_LONG -12  // config.c - Log Path Too Long
#define MALFORMED_ARGS -13    // config.c - optind does not match argc, so there's a malformed input
#define INVALID_FULL_POLICY -14 // config.c - Full-queue policy is invalid
#define INVALID_CONNECTION_COUNT                                                                   \
    -15                           // config.c - Connection count invalid (this is loadgen specific)
#define INVALID_ROUTE_WEIGHTS -16 // config.c - Route weights list is invalid (loadgen specific)
#define DURATION_OOB -17          // config.c - Duration Out Of Bounds (loadgen specific)

// LOGGING
#define MAX_LOG_BUFFER 4096
#define NO_FILE_LOGGING (-1)
#define LOG_FILE_MODE 0644

// WORKER STATES
#define WORKER_RUNNING 'R' // ready or running on a CPU
#define WORKER_IDLE 'I'    // waiting on full_slots for work
#define WORKER_BLOCKED 'B' // blocked on I/O or a sleep while serving
#define WORKER_LOCK 'L'    // waiting on the queue mutex

// HTTP REQUESTS
#define REQUEST_BUFFER_SIZE 2048
#define UNREAD_DRAIN_SIZE 512 // chunk size for discarding unread request bytes before close

// HTTP STATUS CODES
#define HTTP_OK 200
#define HTTP_BAD_REQUEST 400
#define HTTP_NOT_FOUND 404
#define HTTP_METHOD_NOT_ALLOWED 405
#define HTTP_REQUEST_TIMEOUT 408

// queue_item.status_code values that are not HTTP status codes
#define STATUS_NOT_READ 0       // the request has not been read yet
#define STATUS_NO_RESPONSE (-1) // the client closed or the read failed, so nothing is sent

#endif
