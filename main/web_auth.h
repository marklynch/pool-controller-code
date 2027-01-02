#ifndef WEB_AUTH_H
#define WEB_AUTH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#include "esp_http_server.h"

/**
 * The web UI's device password and login.
 *
 * NVS holds a salted PBKDF2 hash of the password and one random session
 * token. A browser that logs in gets the token as a cookie; every logged-in
 * browser has the same one, so replacing it signs all of them out.
 *
 * Everything but web_auth_init runs on the HTTP server's only task, so the
 * state needs no lock.
 */

/** What a route exposes, which decides who may use it. */
typedef enum {
    ACCESS_ASSET,       // Fixed content, the same on every device: no checks at all
    ACCESS_STATUS,      // Read-only pool and device state: open
    ACCESS_LOGIN,       // Logging in: open
    ACCESS_PASSWORD,    // Setting the password: open until there is one, then needs a login
    ACCESS_SETUP,       // WiFi setup: as SETTINGS, but also open in the rescue portal until there is a password
    ACCESS_SETTINGS,    // Shows or changes settings: needs a login, so a password must be set first
} route_access_t;

/** Whether a request may use a route with this access level. */
bool web_auth_access_allowed(route_access_t access, bool password_set,
                             bool logged_in, bool portal_active);

/** Load the password hash and session token. Call once NVS is up, before the
 *  HTTP server starts. */
void web_auth_init(void);

/** True once a device password has been set. */
bool web_auth_password_set(void);

/** NULL if `password` can be used as a device password, else why not. */
const char *web_auth_password_error(const char *password);

/** Store a new password and replace the session token. Takes a moment: the
 *  hash is slow by design. */
esp_err_t web_auth_set_password(const char *password);

typedef enum {
    WEB_AUTH_OK,
    WEB_AUTH_WRONG,
    WEB_AUTH_LOCKED,    // Too many wrong passwords: not checked, try later
} web_auth_result_t;

/** Check a password, counting wrong ones towards the lockout. */
web_auth_result_t web_auth_check_password(const char *password);

/** Seconds until passwords are checked again, 0 if they are now. */
uint32_t web_auth_lockout_seconds(void);

/** Replace the session token, which signs out every browser. */
esp_err_t web_auth_sign_out_all(void);

#define WEB_AUTH_COOKIE_MAX 128

/** Set-Cookie value that logs a browser in. */
void web_auth_login_cookie(char *buf, size_t len);

/** Set-Cookie value that clears it again. */
void web_auth_logout_cookie(char *buf, size_t len);

/** Whether a Cookie header value (may be NULL) holds the session token. */
bool web_auth_cookie_valid(const char *cookies);

/** web_auth_cookie_valid() applied to a request's Cookie header. */
bool web_auth_request_logged_in(httpd_req_t *req);

#endif // WEB_AUTH_H
