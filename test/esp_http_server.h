/**
 * Mock esp_http_server.h for host-based testing
 */

#ifndef ESP_HTTP_SERVER_H
#define ESP_HTTP_SERVER_H

#include <stddef.h>
#include "esp_err.h"

typedef void *httpd_handle_t;

// Request headers are supplied by the test (see test_web_origin.c)
typedef struct {
    int method;
    const char *uri;
} httpd_req_t;

#define HTTP_GET  1
#define HTTP_POST 3

#define ESP_ERR_HTTPD_RESULT_TRUNC 0xb004

size_t httpd_req_get_hdr_value_len(httpd_req_t *r, const char *field);
esp_err_t httpd_req_get_hdr_value_str(httpd_req_t *r, const char *field, char *val, size_t val_size);

#endif // ESP_HTTP_SERVER_H
