#ifndef REQUEST_PARSE_H
#define REQUEST_PARSE_H

#define MAX_REQ_LINE_LEN 255

#include "../../common/include/routes.h"

typedef enum {
    REQ_OK,          // 200
    REQ_BAD_REQ,     // 400
    REQ_NOT_FOUND,   // 404
    REQ_NOT_ALLOWED, // 405
} request_status;

/**
 * @brief Parses the request string, returns the route for
 * the request and a status.
 * 
 * @param request the unparsed request
 * @param out_route the resulting route built from the request (if valid)
 * 
 * @return request_status
 */
request_status request_parse(const char *request, route_id *out_route);

#endif