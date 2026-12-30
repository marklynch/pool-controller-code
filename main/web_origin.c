#include "web_origin.h"
#include "config.h"
#include "wifi_provisioning.h"
#include "esp_log.h"
#include "lwip/sockets.h"   // inet_pton, AF_INET, AF_INET6
#include <ctype.h>
#include <string.h>
#include <strings.h>

static const char *TAG = "WEB_ORIGIN";

#define MDNS_DOMAIN_SUFFIX ".local"

// True for a Host naming this device: an IP literal (a rebinding page can
// only reach us under its own hostname, never an address) or the mDNS name.
// An optional ":port" is ignored.
static bool host_is_trusted(const char *host, const char *mdns_hostname)
{
    // IPv6 literal: "[addr]" or "[addr]:port"
    if (host[0] == '[') {
        const char *close = strchr(host, ']');
        if (!close || (close[1] != '\0' && close[1] != ':')) {
            return false;
        }
        char addr[INET6_ADDRSTRLEN];
        size_t len = (size_t)(close - host - 1);
        if (len == 0 || len >= sizeof(addr)) {
            return false;
        }
        memcpy(addr, host + 1, len);
        addr[len] = '\0';
        struct in6_addr a6;
        return inet_pton(AF_INET6, addr, &a6) == 1;
    }

    const char *colon = strchr(host, ':');
    size_t name_len = colon ? (size_t)(colon - host) : strlen(host);
    if (colon) {
        for (const char *p = colon + 1; *p; p++) {
            if (!isdigit((unsigned char)*p)) {
                return false;
            }
        }
    }

    char name[WEB_ORIGIN_HEADER_MAX];
    if (name_len == 0 || name_len >= sizeof(name)) {
        return false;
    }
    memcpy(name, host, name_len);
    name[name_len] = '\0';

    struct in_addr a4;
    if (inet_pton(AF_INET, name, &a4) == 1) {
        return true;
    }

    size_t mdns_len = mdns_hostname ? strlen(mdns_hostname) : 0;
    return mdns_len > 0 &&
           name_len == mdns_len + strlen(MDNS_DOMAIN_SUFFIX) &&
           strncasecmp(name, mdns_hostname, mdns_len) == 0 &&
           strcasecmp(name + mdns_len, MDNS_DOMAIN_SUFFIX) == 0;
}

bool web_origin_check(const char *origin, const char *host,
                      const char *mdns_hostname, bool portal_active)
{
    if (!origin) {
        return true;
    }
    if (!host) {
        return false;
    }

    // Same-origin: Origin is "scheme://host[:port]", Host is "host[:port]".
    // "null" (sandboxed frames, file://) has no "://" and never matches.
    const char *origin_host = strstr(origin, "://");
    if (!origin_host || strcasecmp(origin_host + 3, host) != 0) {
        return false;
    }

    return portal_active || host_is_trusted(host, mdns_hostname);
}

bool web_origin_host_check(const char *host, const char *mdns_hostname, bool portal_active)
{
    return !host || portal_active || host_is_trusted(host, mdns_hostname);
}

bool web_origin_host_allowed(httpd_req_t *req)
{
    char host[WEB_ORIGIN_HEADER_MAX] = "";
    bool have_host = httpd_req_get_hdr_value_len(req, "Host") > 0;

    // A Host too long for the buffer fails to read, which rejects the request
    bool ok = (!have_host ||
               httpd_req_get_hdr_value_str(req, "Host", host, sizeof(host)) == ESP_OK) &&
              web_origin_host_check(have_host ? host : NULL,
                                    wifi_get_mdns_hostname(), wifi_is_provisioning_active());

    if (!ok) {
        ESP_LOGW(TAG, "Rejected GET %s for unknown host %s", req->uri, host);
    }
    return ok;
}

bool web_origin_request_allowed(httpd_req_t *req)
{
    char origin[WEB_ORIGIN_HEADER_MAX] = "";
    char host[WEB_ORIGIN_HEADER_MAX] = "";

    bool have_origin = httpd_req_get_hdr_value_len(req, "Origin") > 0;
    bool have_host   = httpd_req_get_hdr_value_len(req, "Host") > 0;

    // A header too long for the buffer can't name this device; reading it
    // fails (truncated), which rejects the request.
    bool ok = (!have_origin ||
               httpd_req_get_hdr_value_str(req, "Origin", origin, sizeof(origin)) == ESP_OK) &&
              (!have_host ||
               httpd_req_get_hdr_value_str(req, "Host", host, sizeof(host)) == ESP_OK) &&
              web_origin_check(have_origin ? origin : NULL, have_host ? host : NULL,
                               wifi_get_mdns_hostname(), wifi_is_provisioning_active());

    if (!ok) {
        ESP_LOGW(TAG, "Rejected cross-site %s %s (Origin: %s, Host: %s)",
                 req->method == HTTP_GET ? "GET" : "POST", req->uri,
                 have_origin ? origin : "-", have_host ? host : "-");
    }
    return ok;
}
