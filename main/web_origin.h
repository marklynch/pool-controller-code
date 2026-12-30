#ifndef WEB_ORIGIN_H
#define WEB_ORIGIN_H

#include <stdbool.h>
#include <esp_http_server.h>

/**
 * Cross-site request check for the web UI's state-changing requests (every
 * POST, and the /ws/log WebSocket handshake).
 *
 * A browser sends Origin on both, so a request with no Origin comes from a
 * script or a tool (curl, websocat), which a third-party web page can't
 * drive; it is allowed, with the same access as port 7373. When Origin is
 * present the request must be same-origin (stops CSRF), and Host must name
 * this device: an IP address or its mDNS <hostname>.local (stops DNS
 * rebinding, where Origin and Host are both the attacker's hostname). While
 * the rescue portal is up any Host is accepted, since captive-portal popups
 * open the setup page under whatever hostname the phone probed.
 *
 * @param origin         Origin header value, or NULL if absent
 * @param host           Host header value, or NULL if absent
 * @param mdns_hostname  This device's mDNS hostname, without ".local"
 * @param portal_active  True while the rescue portal is up
 */
bool web_origin_check(const char *origin, const char *host,
                      const char *mdns_hostname, bool portal_active);

/**
 * web_origin_check() applied to a request's headers, with this device's
 * mDNS hostname and portal state. Logs a warning when it rejects.
 */
bool web_origin_request_allowed(httpd_req_t *req);

/**
 * Host check for the web UI's GET requests. A browser leaves Origin off a
 * same-origin GET, so a page using DNS rebinding looks like the device's own
 * pages except for its Host. Host must name this device, as above; any Host
 * is accepted while the rescue portal is up. A request with no Host is
 * allowed: every browser sends one.
 */
bool web_origin_host_check(const char *host, const char *mdns_hostname, bool portal_active);

/**
 * web_origin_host_check() applied to a request's headers, with this device's
 * mDNS hostname and portal state. Logs a warning when it rejects.
 */
bool web_origin_host_allowed(httpd_req_t *req);

#endif // WEB_ORIGIN_H
