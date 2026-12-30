/**
 * Unit tests for the web UI's cross-site request check (main/web_origin.c).
 *
 * To run:
 *   cd test && gcc -I. -I.. -o run_web_origin test_web_origin.c ../main/web_origin.c \
 *       log_capture.c && ./run_web_origin
 */

#include <stdio.h>
#include <stdbool.h>
#include <string.h>
#include "../main/web_origin.h"

static int tests_passed = 0;
static int tests_failed = 0;

#define TEST_ASSERT(condition, message) \
    do { \
        if (condition) { \
            printf("  ✓ PASS: %s\n", message); \
            tests_passed++; \
        } else { \
            printf("  ✗ FAIL: %s\n", message); \
            tests_failed++; \
        } \
    } while(0)

#define MDNS "poolcontrol-A1B2C3"

// ======================================================
// Stubs for the request glue
// ======================================================

static const char *s_origin;
static const char *s_host;
static bool s_portal;

const char *wifi_get_mdns_hostname(void) { return MDNS; }
bool wifi_is_provisioning_active(void) { return s_portal; }

static const char *header(const char *field)
{
    return strcmp(field, "Origin") == 0 ? s_origin :
           strcmp(field, "Host") == 0   ? s_host : NULL;
}

size_t httpd_req_get_hdr_value_len(httpd_req_t *r, const char *field)
{
    (void)r;
    const char *v = header(field);
    return v ? strlen(v) : 0;
}

esp_err_t httpd_req_get_hdr_value_str(httpd_req_t *r, const char *field, char *val, size_t val_size)
{
    (void)r;
    const char *v = header(field);
    if (!v) return ESP_ERR_NOT_FOUND;
    snprintf(val, val_size, "%s", v);
    return strlen(v) >= val_size ? ESP_ERR_HTTPD_RESULT_TRUNC : ESP_OK;
}

// ======================================================
// Tests
// ======================================================

static void expect(const char *origin, const char *host, bool portal, bool expected)
{
    char msg[256];
    snprintf(msg, sizeof(msg), "Origin=%s Host=%s%s -> %s",
             origin ? origin : "(none)", host ? host : "(none)",
             portal ? " [portal]" : "", expected ? "allowed" : "rejected");
    TEST_ASSERT(web_origin_check(origin, host, MDNS, portal) == expected, msg);
}

static void test_no_origin(void)
{
    printf("\nNo Origin (scripts and tools, not a browser):\n");
    expect(NULL, "192.168.1.50", false, true);
    expect(NULL, "pool.example.com", false, true);
    expect(NULL, NULL, false, true);
}

static void test_same_origin_trusted_host(void)
{
    printf("\nSame-origin requests to this device:\n");
    expect("http://192.168.1.50", "192.168.1.50", false, true);
    expect("http://192.168.1.50:8080", "192.168.1.50:8080", false, true);
    expect("http://" MDNS ".local", MDNS ".local", false, true);
    expect("http://POOLCONTROL-a1b2c3.LOCAL", "poolcontrol-a1b2c3.local", false, true);
    expect("http://[fe80::1]", "[fe80::1]", false, true);
    expect("http://[fe80::1]:80", "[fe80::1]:80", false, true);
    expect("http://192.168.4.1", "192.168.4.1", false, true);
}

static void test_cross_site(void)
{
    printf("\nCross-site requests (CSRF):\n");
    expect("http://evil.example", "192.168.1.50", false, false);
    expect("https://evil.example", MDNS ".local", false, false);
    expect("null", "192.168.1.50", false, false);
    expect("http://192.168.1.50", "192.168.1.51", false, false);
    expect("http://192.168.1.50:8080", "192.168.1.50", false, false);
    expect("http://192.168.1.50", NULL, false, false);
}

static void test_dns_rebinding(void)
{
    printf("\nDNS rebinding (Origin matches Host, but Host isn't this device):\n");
    expect("http://evil.example", "evil.example", false, false);
    expect("http://pool.lan", "pool.lan", false, false);
    expect("http://poolcontrol-ffffff.local", "poolcontrol-ffffff.local", false, false);
    expect("http://" MDNS ".local.evil.example", MDNS ".local.evil.example", false, false);
    expect("http://" MDNS, MDNS, false, false);
    expect("http://192.168.1.50.evil.example", "192.168.1.50.evil.example", false, false);
    expect("http://192.168.1.50:80x", "192.168.1.50:80x", false, false);
    expect("http://[fe80::1]x", "[fe80::1]x", false, false);
    expect("http://[evil]", "[evil]", false, false);
}

static void test_portal(void)
{
    printf("\nRescue portal (captive-portal popups use foreign hostnames):\n");
    expect("http://captive.apple.com", "captive.apple.com", true, true);
    expect("http://evil.example", "captive.apple.com", true, false);
}

static void test_request_glue(void)
{
    printf("\nRequest glue:\n");
    httpd_req_t req = { .method = HTTP_POST, .uri = "/reboot" };

    s_origin = "http://192.168.1.50"; s_host = "192.168.1.50"; s_portal = false;
    TEST_ASSERT(web_origin_request_allowed(&req), "same-origin POST allowed");

    s_origin = "http://evil.example"; s_host = "evil.example";
    TEST_ASSERT(!web_origin_request_allowed(&req), "rebinding POST rejected");

    s_portal = true;
    TEST_ASSERT(web_origin_request_allowed(&req), "same-origin POST under any host allowed in portal");
    s_portal = false;

    s_origin = NULL; s_host = "192.168.1.50";
    TEST_ASSERT(web_origin_request_allowed(&req), "POST without Origin allowed");

    static char long_host[200];
    memset(long_host, 'a', sizeof(long_host) - 1);
    s_origin = "http://192.168.1.50"; s_host = long_host;
    TEST_ASSERT(!web_origin_request_allowed(&req), "over-long Host rejected");
}

static void expect_host(const char *host, bool portal, bool expected)
{
    char msg[256];
    snprintf(msg, sizeof(msg), "Host=%s%s -> %s", host ? host : "(none)",
             portal ? " [portal]" : "", expected ? "allowed" : "rejected");
    TEST_ASSERT(web_origin_host_check(host, MDNS, portal) == expected, msg);
}

static void test_get_host(void)
{
    printf("\nGET requests (Host only):\n");
    expect_host("192.168.1.50", false, true);
    expect_host("192.168.1.50:80", false, true);
    expect_host("[fe80::1]", false, true);
    expect_host(MDNS ".local", false, true);
    expect_host(NULL, false, true);
    expect_host("evil.example", false, false);
    expect_host("pool.lan", false, false);
    expect_host("192.168.1.50.evil.example", false, false);
    expect_host("captive.apple.com", true, true);

    httpd_req_t req = { .method = HTTP_GET, .uri = "/status" };
    s_origin = NULL; s_portal = false;
    s_host = "192.168.1.50";
    TEST_ASSERT(web_origin_host_allowed(&req), "GET by IP address allowed");
    s_host = NULL;
    TEST_ASSERT(web_origin_host_allowed(&req), "GET without Host allowed");
    s_host = "evil.example";
    TEST_ASSERT(!web_origin_host_allowed(&req), "rebinding GET rejected");
    s_portal = true;
    TEST_ASSERT(web_origin_host_allowed(&req), "GET under any host allowed in portal");
    s_portal = false;

    static char long_host[200];
    memset(long_host, 'a', sizeof(long_host) - 1);
    s_host = long_host;
    TEST_ASSERT(!web_origin_host_allowed(&req), "GET with over-long Host rejected");
}

int main(void)
{
    printf("========================================\n");
    printf("  web_origin tests\n");
    printf("========================================\n");

    test_no_origin();
    test_same_origin_trusted_host();
    test_cross_site();
    test_dns_rebinding();
    test_portal();
    test_request_glue();
    test_get_host();

    printf("\n========================================\n");
    printf("  Results: %d passed, %d failed\n", tests_passed, tests_failed);
    printf("========================================\n");
    return tests_failed > 0 ? 1 : 0;
}
