#include "unity.h"

#include "../include/request_parse.h"
#include "../../common/include/routes.h"

#include <stdio.h>
#include <string.h>

void setUp(void) {
}
void tearDown(void) {
}

void test_valid_route() {
    const char    *request = "GET /fast HTTP/1.1\r\n\r\n";
    route_id       id;
    request_status status = request_parse(request, &id);
    TEST_ASSERT_EQUAL_INT(REQ_OK, status);
    TEST_ASSERT_EQUAL_INT(ROUTE_FAST, id);
}

void test_unknown_404() {
    const char    *request = "GET /unknown HTTP/1.1\r\n\r\n";
    route_id       id;
    request_status status = request_parse(request, &id);
    TEST_ASSERT_EQUAL_INT(REQ_NOT_FOUND, status);
    TEST_ASSERT_EQUAL_INT(ROUTE_UNKNOWN, id);
}

void test_bad_method_405() {
    const char *request0 = "DELETE /fast HTTP/1.1\r\n\r\n";
    const char *request1 = "POST /api HTTP/1.1\r\n\r\n";
    const char *request2 = "get /slow HTTP/1.1\r\n\r\n";
    route_id    id;

    TEST_ASSERT_EQUAL_INT(REQ_NOT_ALLOWED, request_parse(request0, &id));
    TEST_ASSERT_EQUAL_INT(REQ_NOT_ALLOWED, request_parse(request1, &id));
    TEST_ASSERT_EQUAL_INT(REQ_NOT_ALLOWED, request_parse(request2, &id));
}

void test_null_inputs() {
    const char *request = "GET /fast HTTP/1.1\r\n\r\n";
    route_id    id;

    TEST_ASSERT_EQUAL_INT(REQ_BAD_REQ, request_parse(NULL, &id));
    TEST_ASSERT_EQUAL_INT(REQ_BAD_REQ, request_parse(request, NULL));
}

void test_garbage_400() {
    const char *request0 = "garbage\r\n\r\n";
    const char *request1 = "GET /fast\r\n\r\n";
    const char *request2 = "GET /fast HTTP/1.1 junk\r\n\r\n";
    const char *request3 = "GET /fast FTP/1.1\r\n\r\n";
    const char *request4 = "GET /fast HTTP/1.1";
    const char *request5 = "";
    route_id    id;

    TEST_ASSERT_EQUAL_INT(REQ_BAD_REQ, request_parse(request0, &id));
    TEST_ASSERT_EQUAL_INT(REQ_BAD_REQ, request_parse(request1, &id));
    TEST_ASSERT_EQUAL_INT(REQ_BAD_REQ, request_parse(request2, &id));
    TEST_ASSERT_EQUAL_INT(REQ_BAD_REQ, request_parse(request3, &id));
    TEST_ASSERT_EQUAL_INT(REQ_BAD_REQ, request_parse(request4, &id));
    TEST_ASSERT_EQUAL_INT(REQ_BAD_REQ, request_parse(request5, &id));
}

void test_overlong_line_400(void) {
    char path[400];
    memset(path, 'a', sizeof path - 1);
    path[sizeof path - 1] = '\0';

    char req[512];
    snprintf(req, sizeof req, "GET /%s HTTP/1.1\r\n\r\n", path);

    route_id id;
    TEST_ASSERT_EQUAL_INT(REQ_BAD_REQ, request_parse(req, &id)); // not 404
}

int main(void) {
    UNITY_BEGIN();

    RUN_TEST(test_valid_route);
    RUN_TEST(test_unknown_404);
    RUN_TEST(test_bad_method_405);
    RUN_TEST(test_garbage_400);
    RUN_TEST(test_null_inputs);
    RUN_TEST(test_overlong_line_400);

    return UNITY_END();
}