/**
 * Unit tests for the web UI's device password and login (main/web_auth.c).
 * Run by run_tests.sh.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../main/web_auth.h"
#include "../main/web_routes.h"
#include "../main/config.h"
#include "mbedtls/pkcs5.h"
#include "nvs.h"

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

// ======================================================
// Stubs
// ======================================================

static int64_t s_now_us = 1000000;
int64_t esp_timer_get_time(void) { return s_now_us; }

static uint8_t s_random = 1;
void esp_fill_random(void *buf, size_t len)
{
    for (size_t i = 0; i < len; i++) ((uint8_t *)buf)[i] = s_random++;
}

static const char *s_cookie_header;
size_t httpd_req_get_hdr_value_len(httpd_req_t *r, const char *field)
{
    (void)r;
    return s_cookie_header && strcmp(field, "Cookie") == 0 ? strlen(s_cookie_header) : 0;
}
esp_err_t httpd_req_get_hdr_value_str(httpd_req_t *r, const char *field, char *val, size_t val_size)
{
    (void)r; (void)field;
    snprintf(val, val_size, "%s", s_cookie_header);
    return strlen(s_cookie_header) >= val_size ? ESP_ERR_HTTPD_RESULT_TRUNC : ESP_OK;
}

// ======================================================
// Helpers
// ======================================================

#define PASSWORD "correct horse"

static void factory_reset(void)
{
    nvs_stub_reset();
    web_auth_init();
}

// The "name=value" part of the Set-Cookie value, as a browser sends it back
static void browser_cookie(char *buf, size_t len)
{
    web_auth_login_cookie(buf, len);
    buf[strcspn(buf, ";")] = '\0';
}

// ======================================================
// Tests
// ======================================================

static void test_pbkdf2_stub(void)
{
    printf("\nPBKDF2 test implementation (published vectors):\n");
    static const uint8_t c1[32] = {
        0x12,0x0f,0xb6,0xcf,0xfc,0xf8,0xb3,0x2c,0x43,0xe7,0x22,0x52,0x56,0xc4,0xf8,0x37,
        0xa8,0x65,0x48,0xc9,0x2c,0xcc,0x35,0x48,0x08,0x05,0x98,0x7c,0xb7,0x0b,0xe1,0x7b };
    static const uint8_t c4096[32] = {
        0xc5,0xe4,0x78,0xd5,0x92,0x88,0xc8,0x41,0xaa,0x53,0x0d,0xb6,0x84,0x5c,0x4c,0x8d,
        0x96,0x28,0x93,0xa0,0x01,0xce,0x4e,0x11,0xa4,0x96,0x38,0x73,0xaa,0x98,0x13,0x4a };
    uint8_t out[32];
    mbedtls_pkcs5_pbkdf2_hmac_ext(MBEDTLS_MD_SHA256, (const uint8_t *)"password", 8,
                                  (const uint8_t *)"salt", 4, 1, 32, out);
    TEST_ASSERT(memcmp(out, c1, 32) == 0, "1 iteration");
    mbedtls_pkcs5_pbkdf2_hmac_ext(MBEDTLS_MD_SHA256, (const uint8_t *)"password", 8,
                                  (const uint8_t *)"salt", 4, 4096, 32, out);
    TEST_ASSERT(memcmp(out, c4096, 32) == 0, "4096 iterations");
}

static void test_access(void)
{
    printf("\nAccess rules:\n");
    static const struct {
        route_access_t access;
        const char *name;
        // [password set][logged in][portal up]. No password but logged in
        // can't happen; it must still not open settings.
        bool allowed[2][2][2];
    } rules[] = {
        { ACCESS_ASSET,    "asset",    { { {1,1}, {1,1} }, { {1,1}, {1,1} } } },
        { ACCESS_STATUS,   "status",   { { {1,1}, {1,1} }, { {1,1}, {1,1} } } },
        { ACCESS_LOGIN,    "login",    { { {1,1}, {1,1} }, { {1,1}, {1,1} } } },
        { ACCESS_PASSWORD, "password", { { {1,1}, {1,1} }, { {0,0}, {1,1} } } },
        { ACCESS_SETUP,    "setup",    { { {0,1}, {0,1} }, { {0,0}, {1,1} } } },
        { ACCESS_SETTINGS, "settings", { { {0,0}, {0,0} }, { {0,0}, {1,1} } } },
    };
    for (size_t i = 0; i < sizeof(rules) / sizeof(rules[0]); i++) {
        for (int n = 0; n < 8; n++) {
            bool set = n & 4, in = n & 2, portal = n & 1;
            char msg[128];
            snprintf(msg, sizeof(msg), "%s: password %s, %s%s -> %s", rules[i].name,
                     set ? "set" : "not set", in ? "logged in" : "logged out",
                     portal ? ", portal" : "", rules[i].allowed[set][in][portal] ? "allowed" : "refused");
            TEST_ASSERT(web_auth_access_allowed(rules[i].access, set, in, portal) ==
                        rules[i].allowed[set][in][portal], msg);
        }
    }
}

typedef struct {
    const char *uri;
    int method;
    route_access_t access;
} test_route_t;

static const test_route_t *find_route(const test_route_t *routes, size_t count,
                                      const char *uri, int method)
{
    for (size_t i = 0; i < count; i++) {
        if (routes[i].method == method && strcmp(routes[i].uri, uri) == 0) return &routes[i];
    }
    return NULL;
}

static void test_routes(void)
{
    printf("\nAccess level of each route:\n");

    // The firmware's own list
#define ROUTE_ROW(uri, method, access, handler) { uri, method, access },
    static const test_route_t routes[] = { WEB_ROUTES(ROUTE_ROW) };
#undef ROUTE_ROW

    // The only routes that may be used without ACCESS_SETTINGS. Add one here
    // only if it is safe for anyone on the network.
    static const test_route_t exceptions[] = {
        { "/",             HTTP_GET,  ACCESS_STATUS },
        { "/status",       HTTP_GET,  ACCESS_STATUS },
        { "/status_view",  HTTP_GET,  ACCESS_STATUS },
        { "/update/check", HTTP_GET,  ACCESS_STATUS },
        { "/login",        HTTP_GET,  ACCESS_LOGIN },
        { "/login",        HTTP_POST, ACCESS_LOGIN },
        { "/password",     HTTP_GET,  ACCESS_PASSWORD },
        { "/password",     HTTP_POST, ACCESS_PASSWORD },
        { "/wifi",         HTTP_GET,  ACCESS_SETUP },
        { "/scan",         HTTP_GET,  ACCESS_SETUP },
        { "/provision",    HTTP_POST, ACCESS_SETUP },
        { "/static/*",     HTTP_GET,  ACCESS_ASSET },
        { "/favicon.ico",  HTTP_GET,  ACCESS_ASSET },
        { "/robots.txt",   HTTP_GET,  ACCESS_ASSET },
    };
    const size_t route_count = sizeof(routes) / sizeof(routes[0]);
    const size_t exception_count = sizeof(exceptions) / sizeof(exceptions[0]);

    char msg[128];
    for (size_t i = 0; i < route_count; i++) {
        const test_route_t *e = find_route(exceptions, exception_count, routes[i].uri, routes[i].method);
        snprintf(msg, sizeof(msg), "%s %s: %s", routes[i].method == HTTP_POST ? "POST" : "GET",
                 routes[i].uri, e ? "its listed exception" : "needs the settings login");
        TEST_ASSERT(routes[i].access == (e ? e->access : ACCESS_SETTINGS), msg);
    }
    for (size_t i = 0; i < exception_count; i++) {
        if (!find_route(routes, route_count, exceptions[i].uri, exceptions[i].method)) {
            snprintf(msg, sizeof(msg), "exception %s is still a route", exceptions[i].uri);
            TEST_ASSERT(false, msg);
        }
    }
}

static void test_password(void)
{
    printf("\nPassword:\n");
    factory_reset();
    TEST_ASSERT(!web_auth_password_set(), "none set on a new device");
    TEST_ASSERT(web_auth_check_password("") == WEB_AUTH_WRONG, "empty password refused when none is set");
    TEST_ASSERT(web_auth_check_password(PASSWORD) == WEB_AUTH_WRONG, "any password refused when none is set");

    TEST_ASSERT(web_auth_password_error(NULL) != NULL, "missing password rejected");
    TEST_ASSERT(web_auth_password_error("1234567") != NULL, "7 characters rejected");
    TEST_ASSERT(web_auth_password_error("12345678") == NULL, "8 characters accepted");
    char longest[WEB_AUTH_PASSWORD_MAX + 2];
    memset(longest, 'x', sizeof(longest));
    longest[WEB_AUTH_PASSWORD_MAX + 1] = '\0';
    TEST_ASSERT(web_auth_password_error(longest) != NULL, "over-long password rejected");
    TEST_ASSERT(web_auth_set_password(longest) != ESP_OK && !web_auth_password_set(), "and not stored");
    longest[WEB_AUTH_PASSWORD_MAX] = '\0';
    TEST_ASSERT(web_auth_password_error(longest) == NULL, "longest password accepted");

    TEST_ASSERT(web_auth_set_password(PASSWORD) == ESP_OK && web_auth_password_set(), "password set");
    TEST_ASSERT(web_auth_check_password(PASSWORD) == WEB_AUTH_OK, "right password accepted");
    TEST_ASSERT(web_auth_check_password("correct horsf") == WEB_AUTH_WRONG, "wrong password refused");

    web_auth_init();
    TEST_ASSERT(web_auth_password_set(), "still set after a restart");
    TEST_ASSERT(web_auth_check_password(PASSWORD) == WEB_AUTH_OK, "still accepted after a restart");

    factory_reset();
    TEST_ASSERT(!web_auth_password_set(), "gone after erasing NVS");
}

static void test_damaged_record(void)
{
    printf("\nUnreadable saved password:\n");
    factory_reset();
    nvs_handle_t h;
    nvs_open("web_auth", NVS_READWRITE, &h);
    nvs_set_blob(h, "password", "short", 5);
    nvs_close(h);
    web_auth_init();
    TEST_ASSERT(web_auth_password_set(), "counts as set, so the device isn't open");
    TEST_ASSERT(web_auth_check_password(PASSWORD) == WEB_AUTH_WRONG, "no password matches");
    char cookie[WEB_AUTH_COOKIE_MAX];
    browser_cookie(cookie, sizeof(cookie));
    TEST_ASSERT(!web_auth_cookie_valid(cookie), "empty token doesn't log in");
}

static void test_session(void)
{
    printf("\nSession cookie:\n");
    char cookie[WEB_AUTH_COOKIE_MAX], other[WEB_AUTH_COOKIE_MAX * 2];

    factory_reset();
    browser_cookie(cookie, sizeof(cookie));
    TEST_ASSERT(!web_auth_cookie_valid(cookie), "not logged in before a password is set");

    web_auth_set_password(PASSWORD);
    web_auth_login_cookie(cookie, sizeof(cookie));
    TEST_ASSERT(strlen(cookie) < sizeof(cookie) - 1 && strstr(cookie, "SameSite=Lax") != NULL, "Set-Cookie fits");
    TEST_ASSERT(strstr(cookie, "HttpOnly") != NULL, "hidden from scripts");

    browser_cookie(cookie, sizeof(cookie));
    TEST_ASSERT(web_auth_cookie_valid(cookie), "accepted");
    snprintf(other, sizeof(other), "a=1; %s; b=2", cookie);
    TEST_ASSERT(web_auth_cookie_valid(other), "accepted among other cookies");
    snprintf(other, sizeof(other), "pool_session=old; %s", cookie);
    TEST_ASSERT(web_auth_cookie_valid(other), "accepted after a stale one");
    snprintf(other, sizeof(other), "x%s", cookie);
    TEST_ASSERT(!web_auth_cookie_valid(other), "another cookie's name ending the same refused");
    snprintf(other, sizeof(other), "a=%s", cookie);
    TEST_ASSERT(!web_auth_cookie_valid(other), "token inside another cookie refused");
    snprintf(other, sizeof(other), "%s0", cookie);
    TEST_ASSERT(!web_auth_cookie_valid(other), "longer value refused");
    snprintf(other, sizeof(other), "%s", cookie);
    other[strlen(other) - 1] = '\0';
    TEST_ASSERT(!web_auth_cookie_valid(other), "shorter value refused");
    snprintf(other, sizeof(other), "%s", cookie);
    other[strlen(other) - 1] ^= 1;
    TEST_ASSERT(!web_auth_cookie_valid(other), "one wrong character refused");
    TEST_ASSERT(!web_auth_cookie_valid(NULL) && !web_auth_cookie_valid("") &&
                !web_auth_cookie_valid("; ;") && !web_auth_cookie_valid("pool_session="),
                "missing and empty cookies refused");

    httpd_req_t req = { .method = HTTP_GET, .uri = "/device" };
    s_cookie_header = NULL;
    TEST_ASSERT(!web_auth_request_logged_in(&req), "request without cookies refused");
    s_cookie_header = cookie;
    TEST_ASSERT(web_auth_request_logged_in(&req), "request with the cookie accepted");

    web_auth_init();
    TEST_ASSERT(web_auth_cookie_valid(cookie), "survives a restart");
    web_auth_sign_out_all();
    TEST_ASSERT(!web_auth_cookie_valid(cookie), "ended by signing out everywhere");
    TEST_ASSERT(web_auth_check_password(PASSWORD) == WEB_AUTH_OK, "which keeps the password");
    browser_cookie(cookie, sizeof(cookie));
    web_auth_init();
    TEST_ASSERT(web_auth_cookie_valid(cookie), "new token survives a restart");
    web_auth_set_password("another password");
    TEST_ASSERT(!web_auth_cookie_valid(cookie), "ended by changing the password");
    TEST_ASSERT(web_auth_check_password(PASSWORD) == WEB_AUTH_WRONG, "old password refused");
}

static void test_lockout(void)
{
    printf("\nWrong-password limit:\n");
    char cookie[WEB_AUTH_COOKIE_MAX];
    factory_reset();
    web_auth_set_password(PASSWORD);
    browser_cookie(cookie, sizeof(cookie));

    for (int i = 1; i < WEB_AUTH_MAX_FAILURES; i++) web_auth_check_password("wrong password");
    TEST_ASSERT(web_auth_lockout_seconds() == 0, "no lockout before the limit");
    TEST_ASSERT(web_auth_check_password(PASSWORD) == WEB_AUTH_OK, "right password resets the count");

    for (int i = 0; i < WEB_AUTH_MAX_FAILURES; i++) web_auth_check_password("wrong password");
    TEST_ASSERT(web_auth_lockout_seconds() == WEB_AUTH_LOCKOUT_MIN_S, "locked at the limit");
    TEST_ASSERT(web_auth_check_password(PASSWORD) == WEB_AUTH_LOCKED, "right password refused while locked");
    TEST_ASSERT(web_auth_cookie_valid(cookie), "existing logins keep working");

    s_now_us += (int64_t)WEB_AUTH_LOCKOUT_MIN_S * 1000000;
    TEST_ASSERT(web_auth_check_password("wrong password") == WEB_AUTH_WRONG, "checked again afterwards");
    TEST_ASSERT(web_auth_lockout_seconds() == WEB_AUTH_LOCKOUT_MIN_S * 2, "and locked for twice as long");

    for (int i = 0; i < 40; i++) {
        s_now_us += (int64_t)WEB_AUTH_LOCKOUT_MAX_S * 1000000;
        web_auth_check_password("wrong password");
    }
    TEST_ASSERT(web_auth_lockout_seconds() == WEB_AUTH_LOCKOUT_MAX_S, "up to the maximum");
    s_now_us += (int64_t)WEB_AUTH_LOCKOUT_MAX_S * 1000000;
    TEST_ASSERT(web_auth_check_password(PASSWORD) == WEB_AUTH_OK, "right password accepted once it ends");
}

int main(void)
{
    printf("========================================\n");
    printf("  web_auth tests\n");
    printf("========================================\n");

    test_pbkdf2_stub();
    test_access();
    test_routes();
    test_password();
    test_damaged_record();
    test_session();
    test_lockout();

    printf("\n========================================\n");
    printf("  Results: %d passed, %d failed\n", tests_passed, tests_failed);
    printf("========================================\n");
    return tests_failed > 0 ? 1 : 0;
}
