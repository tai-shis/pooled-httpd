#include <stddef.h>
#include <string.h>
#include <stdio.h>
#include "include/request_parse.h"
#include "./../common/include/constants.h"

// Get the first line of the HTTP request
static int get_first_line(const char *request, char *out_path, size_t out_size) {
    const char *line_end = strstr(request, "\r\n");
    if (!line_end) {
        return ERROR;
    }

    size_t req_size = (size_t)(line_end - request);
    if (req_size > MAX_REQ_LINE_LEN || req_size >= out_size) {
        return ERROR;
    }

    memcpy(out_path, request, req_size);
    out_path[req_size] = '\0';

    return SUCCESS;
}

request_status request_parse(const char *request, route_id *out_route) {
    if (!request || !out_route) {
        return REQ_BAD_REQ;
    }

    // Get first line of the request
    const char line[MAX_REQ_LINE_LEN + 1];
    int        status = get_first_line(request, line, sizeof line);
    if (status != SUCCESS) {
        return REQ_BAD_REQ;
    }

    // split into method, path, version
    char method[16], path[MAX_REQ_LINE_LEN + 1], version[16], invalid_extra[2];
    int  num_filled = sscanf(line, "%15s %255s %15s %1s", method, path, version, invalid_extra);
    if (num_filled != 3) {
        return REQ_BAD_REQ;
    }

    if (strncmp(version, "HTTP/", 5) != 0) {
        return REQ_BAD_REQ;
    }

    // Anythings besides GET is invalid
    // This could also indicate something like: /path METHOD, which is also invalid
    if (strcmp(method, "GET") != 0) {
        return REQ_NOT_ALLOWED;
    }

    route_id id = route_from_path(path);
    *out_route  = id;
    // printf("%s - ID: %d\n", request, id);
    if (id == ROUTE_UNKNOWN) {
        return REQ_NOT_FOUND;
    }

    return REQ_OK;
}