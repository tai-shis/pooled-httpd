#ifndef TPR_H
#define TPR_H

#include "serve.h"

#include <stdatomic.h>

typedef struct tpr tpr;

/* What tpr_dispatch returns when it starts a thread, and when it cannot. */
typedef enum {
    TPR_STARTED = 0, /* a detached thread now owns fd */
    TPR_FAILED  = -1 /* no thread was started, so the caller still owns fd */
} tpr_status;

/**
 * @brief Prepares the thread-per-request model
 *
 * The tpr does NOT own anything in context since the caller creates them before
 * tpr_start() and destroys them after tpr_stop().
 *
 * @param context Shared settings. Copied, so it can be a local
 * @return The tpr, or NULL on bad arguments or if it could not be allocated
 */
tpr *tpr_start(const serve_context *context);

/**
 * @brief Starts a thread that serves one connection through
 * serve_request. Runs in the acceptor, so it never blocks on the client.
 *
 * @param t The tpr
 * @param fd The accepted connection
 * @return TPR_STARTED, or TPR_FAILED
 */
tpr_status tpr_dispatch(tpr *t, int fd);

/**
 * @brief Number of request threads running right now
 *
 * @param t The tpr
 * @return The live thread count
 */
int tpr_get_live_threads(const tpr *t);

/**
 * @brief Waits until every request thread has finished, then frees the tpr.
 * The threads are detached, so this waits on the live count instead of joining.
 * Safe to call with NULL.
 *
 * @param t The tpr
 */
void tpr_stop(tpr *t);

#endif
