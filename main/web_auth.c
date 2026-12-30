#include "web_auth.h"
#include "config.h"

#include "nvs.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "mbedtls/pkcs5.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *TAG = "WEB_AUTH";

#define _STR(x)  #x
#define STR(x)   _STR(x)

#define WEB_AUTH_NVS_NAMESPACE     "web_auth"
#define WEB_AUTH_NVS_KEY_PASSWORD  "password"
#define WEB_AUTH_NVS_KEY_TOKEN     "token"

#define COOKIE_NAME     "pool_session"
#define TOKEN_BYTES     16
#define TOKEN_HEX_LEN   (TOKEN_BYTES * 2)

// Stored as a blob. The iteration count is kept with the hash, so changing
// WEB_AUTH_PBKDF2_ITERATIONS doesn't invalidate a saved password.
typedef struct {
    uint32_t iterations;
    uint8_t salt[16];
    uint8_t hash[32];
} password_record_t;

static password_record_t s_password;
static bool s_password_set;
static char s_token_hex[TOKEN_HEX_LEN + 1];     // Empty: nobody can be logged in

static int s_failures;                          // Wrong passwords since the last right one
static int64_t s_locked_until_us;

// ======================================================
// Helpers
// ======================================================

// Compare without stopping at the first difference, so the time taken says
// nothing about how much matched
static bool equal_constant_time(const void *a, const void *b, size_t len)
{
    const volatile uint8_t *pa = a, *pb = b;
    uint8_t diff = 0;
    for (size_t i = 0; i < len; i++) {
        diff |= pa[i] ^ pb[i];
    }
    return diff == 0;
}

static bool hash_password(const char *password, const password_record_t *rec,
                          uint8_t out[sizeof(rec->hash)])
{
    int64_t start_us = esp_timer_get_time();
    int err = mbedtls_pkcs5_pbkdf2_hmac_ext(MBEDTLS_MD_SHA256,
                                            (const unsigned char *)password, strlen(password),
                                            rec->salt, sizeof(rec->salt), rec->iterations,
                                            sizeof(rec->hash), out);
    if (err != 0) {
        ESP_LOGE(TAG, "Password hashing failed: -0x%04x", (unsigned)-err);
        return false;
    }
    ESP_LOGI(TAG, "Password hashed in %d ms", (int)((esp_timer_get_time() - start_us) / 1000));
    return true;
}

static void token_to_hex(const uint8_t token[TOKEN_BYTES])
{
    for (int i = 0; i < TOKEN_BYTES; i++) {
        snprintf(&s_token_hex[i * 2], 3, "%02x", token[i]);
    }
}

// Store a new session token, and with it `rec` if not NULL, then use them.
// Nothing changes in memory unless the commit succeeds.
static esp_err_t store(const password_record_t *rec)
{
    uint8_t token[TOKEN_BYTES];
    esp_fill_random(token, sizeof(token));

    nvs_handle_t nvs;
    esp_err_t err = nvs_open(WEB_AUTH_NVS_NAMESPACE, NVS_READWRITE, &nvs);
    if (err == ESP_OK) {
        // Token first: if the password then fails to save, the old one still
        // works and browsers are only signed out at the next restart
        err = nvs_set_blob(nvs, WEB_AUTH_NVS_KEY_TOKEN, token, sizeof(token));
        if (err == ESP_OK && rec) {
            err = nvs_set_blob(nvs, WEB_AUTH_NVS_KEY_PASSWORD, rec, sizeof(*rec));
        }
        if (err == ESP_OK) {
            err = nvs_commit(nvs);
        }
        nvs_close(nvs);
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to save: %s", esp_err_to_name(err));
        return err;
    }

    if (rec) {
        s_password = *rec;
        s_password_set = true;
    }
    token_to_hex(token);
    return ESP_OK;
}

// ======================================================
// Access rules
// ======================================================

bool web_auth_access_allowed(route_access_t access, bool password_set,
                             bool logged_in, bool portal_active)
{
    switch (access) {
        case ACCESS_ASSET:
        case ACCESS_STATUS:
        case ACCESS_LOGIN:
            return true;
        case ACCESS_PASSWORD:
            return !password_set || logged_in;
        case ACCESS_SETUP:
            return password_set ? logged_in : portal_active;
        case ACCESS_SETTINGS:
            return password_set && logged_in;
    }
    return false;
}

// ======================================================
// Password
// ======================================================

void web_auth_init(void)
{
    s_password_set = false;
    s_token_hex[0] = '\0';
    s_failures = 0;
    s_locked_until_us = 0;
    memset(&s_password, 0, sizeof(s_password));

    nvs_handle_t nvs;
    esp_err_t err = nvs_open(WEB_AUTH_NVS_NAMESPACE, NVS_READONLY, &nvs);
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        return;     // Nothing ever saved
    }
    esp_err_t token_err = err;
    uint8_t token[TOKEN_BYTES];
    if (err == ESP_OK) {
        size_t len = sizeof(s_password);
        err = nvs_get_blob(nvs, WEB_AUTH_NVS_KEY_PASSWORD, &s_password, &len);
        if (err == ESP_OK && len != sizeof(s_password)) {
            err = ESP_ERR_INVALID_STATE;
        }
        len = sizeof(token);
        token_err = nvs_get_blob(nvs, WEB_AUTH_NVS_KEY_TOKEN, token, &len);
        if (token_err == ESP_OK && len != sizeof(token)) {
            token_err = ESP_ERR_INVALID_STATE;
        }
        nvs_close(nvs);
    }
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        return;
    }

    // A password that is there but can't be read still counts as set:
    // treating it as missing would open the device to whoever asks first.
    // Zero iterations means no password matches.
    s_password_set = true;
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Saved password unreadable (%s): erase NVS to set a new one", esp_err_to_name(err));
        memset(&s_password, 0, sizeof(s_password));
        return;
    }
    if (token_err == ESP_OK) {
        token_to_hex(token);
    } else {
        store(NULL);
    }
}

bool web_auth_password_set(void)
{
    return s_password_set;
}

const char *web_auth_password_error(const char *password)
{
    size_t len = password ? strlen(password) : 0;
    if (len < WEB_AUTH_PASSWORD_MIN) {
        return "The device password must be at least " STR(WEB_AUTH_PASSWORD_MIN) " characters";
    }
    if (len > WEB_AUTH_PASSWORD_MAX) {
        return "The device password is too long";
    }
    return NULL;
}

esp_err_t web_auth_set_password(const char *password)
{
    if (web_auth_password_error(password)) {
        return ESP_ERR_INVALID_ARG;
    }
    password_record_t rec = { .iterations = WEB_AUTH_PBKDF2_ITERATIONS };
    esp_fill_random(rec.salt, sizeof(rec.salt));
    if (!hash_password(password, &rec, rec.hash)) {
        return ESP_FAIL;
    }
    esp_err_t err = store(&rec);
    if (err == ESP_OK) {
        s_failures = 0;
        s_locked_until_us = 0;
        ESP_LOGI(TAG, "Device password set");
    }
    return err;
}

uint32_t web_auth_lockout_seconds(void)
{
    int64_t left_us = s_locked_until_us - esp_timer_get_time();
    return left_us > 0 ? (uint32_t)((left_us + 999999) / 1000000) : 0;
}

// Lock out from the WEB_AUTH_MAX_FAILURES-th wrong password on, for twice as
// long after each further one
static void count_failure(void)
{
    s_failures++;
    int over = s_failures - WEB_AUTH_MAX_FAILURES;
    if (over < 0) {
        return;
    }
    uint32_t lock_s = WEB_AUTH_LOCKOUT_MIN_S;
    while (over-- > 0 && lock_s < WEB_AUTH_LOCKOUT_MAX_S) {
        lock_s *= 2;
    }
    if (lock_s > WEB_AUTH_LOCKOUT_MAX_S) {
        lock_s = WEB_AUTH_LOCKOUT_MAX_S;
    }
    s_locked_until_us = esp_timer_get_time() + (int64_t)lock_s * 1000000;
    ESP_LOGW(TAG, "%d wrong passwords in a row: refusing logins for %" PRIu32 " s", s_failures, lock_s);
}

web_auth_result_t web_auth_check_password(const char *password)
{
    if (web_auth_lockout_seconds() > 0) {
        return WEB_AUTH_LOCKED;
    }
    uint8_t hash[sizeof(s_password.hash)];
    // An impossible password can't match, so don't spend time hashing it
    bool ok = s_password_set && s_password.iterations > 0 &&
              !web_auth_password_error(password) &&
              hash_password(password, &s_password, hash) &&
              equal_constant_time(hash, s_password.hash, sizeof(hash));
    if (!ok) {
        count_failure();
        return WEB_AUTH_WRONG;
    }
    s_failures = 0;
    return WEB_AUTH_OK;
}

// ======================================================
// Session
// ======================================================

esp_err_t web_auth_sign_out_all(void)
{
    return store(NULL);
}

void web_auth_login_cookie(char *buf, size_t len)
{
    snprintf(buf, len, COOKIE_NAME "=%s; Path=/; Max-Age=%d; HttpOnly; SameSite=Lax",
             s_token_hex, WEB_AUTH_SESSION_MAX_AGE_S);
}

void web_auth_logout_cookie(char *buf, size_t len)
{
    snprintf(buf, len, COOKIE_NAME "=; Path=/; Max-Age=0; HttpOnly; SameSite=Lax");
}

bool web_auth_cookie_valid(const char *cookies)
{
    if (!s_password_set || s_token_hex[0] == '\0' || !cookies) {
        return false;
    }
    // "name=value; name=value": check every cookie with our name
    const size_t name_len = strlen(COOKIE_NAME "=");
    const char *p = cookies;
    while (*p) {
        p += strspn(p, "; ");
        size_t len = strcspn(p, ";");
        if (len == name_len + TOKEN_HEX_LEN &&
            strncmp(p, COOKIE_NAME "=", name_len) == 0 &&
            equal_constant_time(p + name_len, s_token_hex, TOKEN_HEX_LEN)) {
            return true;
        }
        p += len;
    }
    return false;
}

bool web_auth_request_logged_in(httpd_req_t *req)
{
    // Bounded by CONFIG_HTTPD_MAX_REQ_HDR_LEN
    size_t len = httpd_req_get_hdr_value_len(req, "Cookie");
    if (len == 0) {
        return false;
    }
    char *cookies = malloc(len + 1);
    if (!cookies) {
        return false;
    }
    bool ok = httpd_req_get_hdr_value_str(req, "Cookie", cookies, len + 1) == ESP_OK &&
              web_auth_cookie_valid(cookies);
    free(cookies);
    return ok;
}
