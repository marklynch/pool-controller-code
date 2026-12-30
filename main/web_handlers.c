#include "web_handlers.h"
#include "config.h"
#include "wifi_provisioning.h"
#include "pool_state.h"
#include "mqtt_poolclient.h"
#include "mqtt_discovery.h"
#include "message_decoder.h"
#include "device_address.h"
#include "unknown_buffer.h"
#include "framing.h"
#include "device_serial.h"
#include "firmware_update.h"
#include "firmware_version.h"
#include "usage_report.h"
#include "web_log.h"
#include "web_origin.h"
#include "web_auth.h"
#include "tcp_bridge.h"
#include "system_clock.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_app_desc.h"
#include "esp_app_format.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "nvs_flash.h"
#include <string.h>
#include <inttypes.h>
#include <stdatomic.h>
#include "cJSON.h"
#include <stdlib.h>
#include <time.h>

static const char *TAG = "WEB_HANDLERS";

#define _STR(x)  #x
#define STR(x)   _STR(x)

// Forward declaration - defined in main.c
const char* get_gateway_comms_status_text(uint16_t code);

// ======================================================
// HTML escaping
// ======================================================

// Returns a heap-allocated copy of `input` with &, <, >, ", ' replaced by
// their HTML entities. Caller must free(). Returns NULL on alloc failure.
static char *html_escape(const char *input)
{
    if (!input) return NULL;
    size_t len = 0;
    for (const char *p = input; *p; p++) {
        switch (*p) {
            case '&':  len += 5; break; // &amp;
            case '<':  len += 4; break; // &lt;
            case '>':  len += 4; break; // &gt;
            case '"':  len += 6; break; // &quot;
            case '\'': len += 5; break; // &#39;
            default:   len += 1; break;
        }
    }
    char *out = malloc(len + 1);
    if (!out) return NULL;
    char *q = out;
    for (const char *p = input; *p; p++) {
        switch (*p) {
            case '&':  memcpy(q, "&amp;",  5); q += 5; break;
            case '<':  memcpy(q, "&lt;",   4); q += 4; break;
            case '>':  memcpy(q, "&gt;",   4); q += 4; break;
            case '"':  memcpy(q, "&quot;", 6); q += 6; break;
            case '\'': memcpy(q, "&#39;",  5); q += 5; break;
            default:   *q++ = *p;              break;
        }
    }
    *q = '\0';
    return out;
}

// Sends a complete JSON response.
static esp_err_t send_json(httpd_req_t *req, const char *json)
{
    httpd_resp_set_type(req, "application/json; charset=UTF-8");
    return httpd_resp_send(req, json, HTTPD_RESP_USE_STRLEN);
}

// Sends {"success":false,"message":...} with an HTTP error status. `message`
// is not escaped, so pass only fixed strings. Follow it with
// `return finish_refused(req)`.
static void send_json_error(httpd_req_t *req, const char *status, const char *message)
{
    char json[160];
    snprintf(json, sizeof(json), "{\"success\":false,\"message\":\"%s\"}", message);
    httpd_resp_set_status(req, status);
    send_json(req, json);
}

// What a handler returns after refusing a request without reading its body.
// ESP_OK makes the server read and discard the body first; closing with it
// unread can reset the connection before the browser has seen the reply. A
// large one (a firmware upload) isn't worth reading, so that does close.
static esp_err_t finish_refused(httpd_req_t *req)
{
    return req->content_len <= HTTP_DISCARD_BODY_MAX ? ESP_OK : ESP_FAIL;
}

// Reads a whole JSON request body, which may arrive in several pieces.
// Returns the parsed object (release with cJSON_Delete), or NULL if the body
// is missing, doesn't fit `buf`, or isn't a JSON object.
static cJSON *recv_json(httpd_req_t *req, char *buf, size_t size)
{
    if (req->content_len == 0 || req->content_len >= size) {
        return NULL;
    }
    size_t got = 0;
    while (got < req->content_len) {
        int ret = httpd_req_recv(req, buf + got, req->content_len - got);
        if (ret <= 0) {
            return NULL;
        }
        got += (size_t)ret;
    }
    buf[got] = '\0';
    cJSON *json = cJSON_Parse(buf);
    if (json && !cJSON_IsObject(json)) {
        cJSON_Delete(json);
        return NULL;
    }
    return json;
}

// ======================================================
// Common HTML Page Parts (shell, navigation, footer)
// ======================================================

// Pages with a sidebar entry; indexes NAV_ITEMS.
typedef enum {
    PAGE_HOME,
    PAGE_WIFI,
    PAGE_MQTT,
    PAGE_FIRMWARE,
    PAGE_DEVICE,
    PAGE_STATUS,
    PAGE_UNKNOWN,
    PAGE_LOG,
    PAGE_COUNT
} web_page_t;

// Sidebar entries, in display order. A non-NULL group starts a new labelled
// section above that entry.
static const struct {
    const char *group;
    const char *uri;
    const char *icon;   // app.css .i-<icon> class
    const char *label;
} NAV_ITEMS[PAGE_COUNT] = {
    [PAGE_HOME]     = { NULL,          "/",                  "gauge",    "Dashboard" },
    [PAGE_WIFI]     = { "Settings",    "/wifi",              "wifi",     "WiFi" },
    [PAGE_MQTT]     = { NULL,          "/mqtt_config",       "mqtt",     "MQTT" },
    [PAGE_FIRMWARE] = { NULL,          "/update",            "download", "Firmware" },
    [PAGE_DEVICE]   = { NULL,          "/device",            "cpu",      "Device" },
    [PAGE_STATUS]   = { "Diagnostics", "/status_view",       "braces",   "Status JSON" },
    [PAGE_UNKNOWN]  = { NULL,          "/unknown_msgs_view", "help",     "Unknown messages" },
    [PAGE_LOG]      = { NULL,          "/log_view",          "terminal", "Debug log" },
};

// Sends `s` as one chunk of a chunked response. NULL and empty strings are
// skipped: a zero-length chunk would end the response.
static void send_str(httpd_req_t *req, const char *s)
{
    if (s && s[0] != '\0') {
        httpd_resp_send_chunk(req, s, HTTPD_RESP_USE_STRLEN);
    }
}

// Short hash of this build's ELF, appended to app.css/app.js links so each
// build's pages fetch that build's assets rather than a cached older copy.
static const char *asset_version(void)
{
    static char ver[9];
    if (ver[0] == '\0') {
        esp_app_get_elf_sha256(ver, sizeof(ver));
    }
    return ver;
}

// Streams the document head, top bar, sidebar and the opening <main>. `title`
// is inserted unescaped, so pass only fixed strings. A page without a sidebar
// entry passes PAGE_COUNT.
static void send_page_start(httpd_req_t *req, const char *title, web_page_t page)
{
    const char *ver = asset_version();
    httpd_resp_set_type(req, "text/html; charset=UTF-8");
    // No framing: a click hijacked in a hidden frame would carry this device's
    // own Origin, so web_origin's check would let its POST through
    httpd_resp_set_hdr(req, "X-Frame-Options", "DENY");
    httpd_resp_set_hdr(req, "Content-Security-Policy", "frame-ancestors 'none'");
    send_str(req,
        "<!DOCTYPE html><html lang='en'><head><meta charset='UTF-8'>"
        "<meta name='viewport' content='width=device-width,initial-scale=1'>"
        "<meta name='color-scheme' content='light dark'>"
        "<link rel='icon' type='image/png' href='/static/favicon.png'>"
        "<link rel='icon' type='image/svg+xml' href='/static/favicon.ico'>"
        "<link rel='apple-touch-icon' href='/static/favicon.png'>"
        // Oat themes on data-theme; follow the OS setting, before first paint
        "<script>(function(){const m=matchMedia('(prefers-color-scheme: dark)');"
        "const s=()=>document.documentElement.dataset.theme=m.matches?'dark':'light';"
        "s();m.addEventListener('change',s);})();</script>"
        "<link rel='stylesheet' href='/static/oat.min.css'>"
        "<link rel='stylesheet' href='/static/app.css?v=");
    send_str(req, ver);
    send_str(req, "'><script src='/static/app.js?v=");
    send_str(req, ver);
    send_str(req, "'></script><title>");
    send_str(req, title);
    send_str(req,
        " - Pool Controller</title></head><body><div data-sidebar-layout>"
        "<nav data-topnav>"
        "<button data-sidebar-toggle aria-label='Toggle menu' class='outline'>&#9776;</button>"
        "<span class='brand'><i class='i i-pool' aria-hidden='true'></i>Pool Controller</span>"
        "</nav>"
        "<aside data-sidebar>"
        "<header class='brand'><i class='i i-pool' aria-hidden='true'></i>Pool Controller</header>"
        "<nav><ul>");
    for (int i = 0; i < PAGE_COUNT; i++) {
        if (NAV_ITEMS[i].group) {
            send_str(req, "<li class='nav-group'>");
            send_str(req, NAV_ITEMS[i].group);
            send_str(req, "</li>");
        }
        send_str(req, "<li><a href='");
        send_str(req, NAV_ITEMS[i].uri);
        send_str(req, i == (int)page ? "' aria-current='page'>" : "'>");
        send_str(req, "<i class='i i-");
        send_str(req, NAV_ITEMS[i].icon);
        send_str(req, "' aria-hidden='true'></i>");
        send_str(req, NAV_ITEMS[i].label);
        send_str(req, "</a></li>");
    }
    send_str(req, "</ul></nav><footer><small>");
    send_str(req, esp_app_get_description()->version);
    send_str(req, "</small></footer></aside><main>");
}

// Closes the page opened by send_page_start and ends the chunked response.
static void send_page_end(httpd_req_t *req)
{
    send_str(req, "</main></div></body></html>");
    httpd_resp_send_chunk(req, NULL, 0);
}

// Links a page's own script, static/<name>.js (listed in PAGE_SCRIPTS), at
// this point in the page, with the same ?v=<build hash> as app.js. data_attrs
// passes it values from config.h as attributes such as " data-poll-ms='1000'",
// which the script reads from document.currentScript.dataset; NULL for none.
static void send_page_script(httpd_req_t *req, const char *name, const char *data_attrs)
{
    send_str(req, "<script src='/static/");
    send_str(req, name);
    send_str(req, ".js?v=");
    send_str(req, asset_version());
    send_str(req, "'");
    send_str(req, data_attrs);
    send_str(req, "></script>");
}

// A page whose whole body is one fixed string, followed by its script (see
// send_page_script).
static esp_err_t send_static_page(httpd_req_t *req, const char *title, web_page_t page,
                                  const char *body, const char *script,
                                  const char *script_data_attrs)
{
    send_page_start(req, title, page);
    send_str(req, body);
    send_page_script(req, script, script_data_attrs);
    send_page_end(req);
    return ESP_OK;
}

// ======================================================
// Dashboard (Home) Page Handler
// ======================================================

static void format_uptime(char *buf, size_t len)
{
    uint32_t uptime_s = (uint32_t)((uint64_t)xTaskGetTickCount() * portTICK_PERIOD_MS / 1000);
    uint32_t d = uptime_s / 86400, h = (uptime_s % 86400) / 3600;
    uint32_t m = (uptime_s % 3600) / 60, s = uptime_s % 60;
    if (d > 0)      snprintf(buf, len, "%lud %luh %lum", (unsigned long)d, (unsigned long)h, (unsigned long)m);
    else if (h > 0) snprintf(buf, len, "%luh %lum %lus", (unsigned long)h, (unsigned long)m, (unsigned long)s);
    else            snprintf(buf, len, "%lum %lus", (unsigned long)m, (unsigned long)s);
}

// Connection state shown by the dashboard chips and the Device page. Strings
// are HTML-escaped copies on the heap; release with conn_status_free().
typedef struct {
    char *ssid_esc;         // NULL when the station isn't connected
    int8_t rssi;
    bool wifi_weak;         // Connected, but RSSI below WIFI_RSSI_WEAK_DBM
    bool mqtt_enabled;
    bool mqtt_connected;
    char *broker_esc;
} conn_status_t;

static void conn_status_load(conn_status_t *st)
{
    *st = (conn_status_t){0};
    wifi_ap_record_t ap_info = {0};
    if (esp_wifi_sta_get_ap_info(&ap_info) == ESP_OK) {
        char ssid[33];
        memcpy(ssid, ap_info.ssid, sizeof(ssid) - 1);
        ssid[sizeof(ssid) - 1] = '\0';
        st->ssid_esc = html_escape(ssid);
        st->rssi = ap_info.rssi;
        st->wifi_weak = ap_info.rssi < WIFI_RSSI_WEAK_DBM;
    }
    mqtt_config_t mqtt_config = {0};
    st->mqtt_enabled = mqtt_load_config(&mqtt_config) && mqtt_config.enabled;
    st->mqtt_connected = mqtt_client_is_connected();
    st->broker_esc = html_escape(mqtt_config.broker);
}

static void conn_status_free(conn_status_t *st)
{
    free(st->ssid_esc);
    free(st->broker_esc);
}

// The WiFi status chip: green when connected, amber when the signal is weak,
// red when not connected. A link to `href`, or plain when href is NULL (on
// the WiFi page itself).
static void send_wifi_chip(httpd_req_t *req, const conn_status_t *conn, const char *href)
{
    if (href) {
        send_str(req, "<a class='chip' href='");
        send_str(req, href);
        send_str(req, "'>");
    } else {
        send_str(req, "<span class='chip'>");
    }
    if (conn->ssid_esc) {
        char rssi[24];
        snprintf(rssi, sizeof(rssi), ", %d dBm", conn->rssi);
        send_str(req, conn->wifi_weak ? "<span class='dot warn'></span>WiFi "
                                      : "<span class='dot ok'></span>WiFi ");
        send_str(req, conn->ssid_esc);
        send_str(req, rssi);
        send_str(req, conn->wifi_weak ? " (weak)" : NULL);
    } else {
        send_str(req, "<span class='dot bad'></span>WiFi not connected");
    }
    send_str(req, href ? "</a>" : "</span>");
}

static const char NO_PASSWORD_NOTE[] =
    "<div role='alert' data-variant='warning' class='mb-4'>"
    "<a href='/password'>Set a device password</a> to protect this device. Its settings, firmware "
    "updates and debug log can't be used until you do.</div>";

static const char DASHBOARD_PAGE_HEAD[] =
    "<div class='page-head'>"
    "<h1>Pool <span id='mode'></span></h1>"
    "<small id='updated' class='muted'></small>"
    "</div>"
    "<div class='chips'>";

static const char DASHBOARD_PAGE_BODY[] =
    "<span id='clock-chip' class='chip' hidden></span>"
    "<a id='fw-chip' class='chip' href='/update' hidden></a>"
    "</div>"
    "<div id='err' role='alert' data-variant='danger' hidden class='mb-4'></div>"
    "<div id='cards' class='cards'><p class='muted'>Loading&hellip;</p></div>";

static esp_err_t home_get_handler(httpd_req_t *req)
{
    conn_status_t conn;
    conn_status_load(&conn);
    char uptime[32];
    format_uptime(uptime, sizeof(uptime));

    send_page_start(req, "Dashboard", PAGE_HOME);
    send_str(req, web_auth_password_set() ? NULL : NO_PASSWORD_NOTE);
    send_str(req, DASHBOARD_PAGE_HEAD);

    // Connection chips, rendered here since /status doesn't carry them
    send_wifi_chip(req, &conn, "/wifi");
    if (!conn.mqtt_enabled) {
        send_str(req, "<a class='chip' href='/mqtt_config'><span class='dot'></span>MQTT off</a>");
    } else if (conn.mqtt_connected) {
        send_str(req, "<a class='chip' href='/mqtt_config'><span class='dot ok'></span>MQTT connected</a>");
    } else {
        send_str(req, "<a class='chip' href='/mqtt_config'><span class='dot bad'></span>MQTT disconnected</a>");
    }
    send_str(req, "<a class='chip' href='/device'><i class='i i-clock' aria-hidden='true'></i>Up ");
    send_str(req, uptime);
    send_str(req, "</a>");

    send_str(req, DASHBOARD_PAGE_BODY);
    send_page_script(req, "dashboard",
                     " data-refresh-ms='" STR(WEB_DASHBOARD_REFRESH_MS) "'"
                     " data-stale-s='" STR(WEB_DASHBOARD_STALE_S) "'"
                     " data-drift-warn-min='" STR(WEB_CLOCK_DRIFT_WARN_MIN) "'");
    send_page_end(req);
    conn_status_free(&conn);
    return ESP_OK;
}

// ======================================================
// Device Page Handler
// ======================================================

static void send_kv(httpd_req_t *req, const char *key, const char *value_html)
{
    send_str(req, "<dt>");
    send_str(req, key);
    send_str(req, "</dt><dd>");
    send_str(req, value_html);
    send_str(req, "</dd>");
}

static const char DEVICE_PAGE_HEALTH[] =
    "<dt>Messages</dt><dd id='msgs'>&hellip;</dd>"
    "<dt>Resyncs</dt><dd id='resyncs'>&hellip;</dd>"
    "<dt>Memory</dt><dd id='mem'>&hellip;</dd>"
    "</dl>"
    "<div id='devMsgs' class='table-wrap fit mt-4' hidden><table>"
    "<thead><tr><th>Device</th><th class='num'>Decoded</th><th class='num'>Unknown</th></tr></thead>"
    "<tbody id='devMsgsBody'></tbody></table></div>"
    "</section>"
    "<section class='card'><h2><i class='i i-chart' aria-hidden='true'></i>Anonymous usage reporting</h2>";

// Closes the usage card and opens the TCP bridge card
static const char DEVICE_PAGE_BRIDGE[] =
    "</section>"
    "<section class='card'><h2><i class='i i-terminal' aria-hidden='true'></i>TCP bridge</h2>";

static const char DEVICE_PAGE_TAIL[] =
    "</section>"
    "<section class='card'><h2><i class='i i-lock' aria-hidden='true'></i>Device password</h2>"
    "<div class='action-row'><span>Changing it signs out every browser.</span>"
    "<a href='/password' class='button outline'>Change password</a></div>"
    "<div class='action-row'><span>Sign out of this browser.</span>"
    "<button type='button' id='signOutBtn' class='outline'>Sign out</button></div>"
    "<div class='action-row'><span>Sign out of every browser, including this one.</span>"
    "<button type='button' id='signOutAllBtn' class='outline'>Sign out everywhere</button></div>"
    "<div id='signOutStatus' role='alert' hidden class='mt-2'></div>"
    "</section>"
    "<section class='card danger'><h2><i class='i i-alert' aria-hidden='true'></i>Danger zone</h2>"
    "<div class='action-row'><span>Restart the device without changing the firmware.</span>"
    "<button type='button' id='rebootBtn' class='outline' data-variant='danger'>Restart</button></div>"
    "<div class='action-row'><span>Re-create this device's Home Assistant entities with the current "
    "entity ID naming. Dashboards, automations and history using the old IDs will need updating. "
    "Resetting restarts the device.</span>"
    "<button type='button' id='haResetBtn' class='outline' data-variant='danger'>Reset entities</button></div>"
    "<div id='dangerStatus' role='alert' hidden class='mt-2'></div>"
    "</section></div>";

static const char TCP_BRIDGE_DESC[] =
    "<p>Raw access to the pool bus on TCP port " STR(TCP_BRIDGE_PORT) ", for <code>nc</code> and "
    "scripts. It streams the full device log and sends any hex frame typed into it to the bus. "
    "The device password doesn't protect it, so anyone on your network can use it while it is on: leave it off unless "
    "you need it. The <a href='/log_view'>Debug log</a> page does the same in the browser.</p>";

static const char USAGE_REPORT_DESC[] =
    "<p>Help shape the project by showing how many devices run each "
    "release. Twice a day this device shares a random install ID and its "
    "firmware version, never anything about your pool, network or hardware. "
    "<a href='" USAGE_REPORT_README_URL "' target='_blank'>What is shared</a></p>";

// Forward declaration - shared with the firmware page below
static void send_settings_toggle(httpd_req_t *req, const char *id, const char *url,
                                 const char *label, bool checked, const char *desc_html);

static esp_err_t device_get_handler(httpd_req_t *req)
{
    const esp_app_desc_t *app_desc = esp_app_get_description();
    char buf[160];

    conn_status_t conn;
    conn_status_load(&conn);

    send_page_start(req, "Device", PAGE_DEVICE);
    send_str(req, "<div class='page-head'><h1>Device</h1></div>"
                  "<div class='cards wide'>"
                  "<section class='card'><h2><i class='i i-cpu' aria-hidden='true'></i>System</h2><dl class='kv'>");

    const char *mdns_host = wifi_get_mdns_hostname();
    snprintf(buf, sizeof(buf), "<a href='http://%s.local/'>%s.local</a>", mdns_host, mdns_host);
    send_kv(req, "Hostname", buf);
    send_kv(req, "IP address", wifi_get_device_ip());
    if (conn.ssid_esc) {
        send_str(req, "<dt>WiFi</dt><dd>");
        send_str(req, conn.ssid_esc);
        snprintf(buf, sizeof(buf), " (%d dBm%s)</dd>", conn.rssi, conn.wifi_weak ? ", weak" : "");
        send_str(req, buf);
    } else {
        send_kv(req, "WiFi", "Not connected");
    }
    if (conn.mqtt_enabled) {
        send_str(req, "<dt>MQTT</dt><dd>");
        send_str(req, conn.mqtt_connected ? "Connected" : "Disconnected");
        send_str(req, " (");
        send_str(req, conn.broker_esc);
        send_str(req, ")</dd>");
    } else {
        send_kv(req, "MQTT", "Disabled");
    }

    char serial[DEVICE_SERIAL_LEN];
    device_get_serial(serial, sizeof(serial));
    send_kv(req, "Serial", serial);
    send_kv(req, "Firmware", app_desc->version);
    send_kv(req, "Project", app_desc->project_name);
    snprintf(buf, sizeof(buf), "%s %s", app_desc->date, app_desc->time);
    send_kv(req, "Built", buf);
    snprintf(buf, sizeof(buf), "v%" PRIu32 " (%s)", firmware_update_bootloader_version(),
             firmware_update_bootloader_has_rollback()
                 ? "update rollback" : "no update rollback - flash over USB to get it");
    send_kv(req, "Bootloader", buf);
    format_uptime(buf, sizeof(buf));
    send_kv(req, "Uptime", buf);
    send_str(req, "</dl></section>"
                  "<section class='card'><h2><i class='i i-gauge' aria-hidden='true'></i>Bus and memory</h2><dl class='kv'>");

    send_str(req, DEVICE_PAGE_HEALTH);
    send_settings_toggle(req, "usageReport", "/usage_report",
                         "Share anonymous usage",
                         usage_report_get_enabled(), USAGE_REPORT_DESC);
    send_str(req, DEVICE_PAGE_BRIDGE);
    send_settings_toggle(req, "tcpBridge", "/tcp_bridge",
                         "Enable TCP bridge",
                         tcp_bridge_get_enabled(), TCP_BRIDGE_DESC);
    send_str(req, DEVICE_PAGE_TAIL);
    send_page_script(req, "device", NULL);
    send_page_end(req);

    conn_status_free(&conn);
    return ESP_OK;
}

// ======================================================
// WiFi Config Page Handler
// ======================================================

// Choosing a device password: on the WiFi page during first setup, and on the
// password page. newPassword() in app.js reads and checks the two fields.
#define NEW_PASSWORD_FIELDS \
    "<div data-field>" \
        "<label for='newPassword'>New device password</label>" \
        "<input type='password' id='newPassword' autocomplete='new-password' " \
        "minlength='" STR(WEB_AUTH_PASSWORD_MIN) "' maxlength='" STR(WEB_AUTH_PASSWORD_MAX) "' required>" \
        "<small class='muted'>At least " STR(WEB_AUTH_PASSWORD_MIN) " characters</small>" \
    "</div>" \
    "<div data-field>" \
        "<label for='newPassword2'>Repeat the new device password</label>" \
        "<input type='password' id='newPassword2' autocomplete='new-password' " \
        "maxlength='" STR(WEB_AUTH_PASSWORD_MAX) "' required>" \
    "</div>"

// HTML page for WiFi provisioning
static const char WIFI_PAGE_HEAD[] =
    "<div class='page-head'><h1>WiFi</h1></div>"
    "<p class='lead'>Choose the network this device joins. Connecting restarts the device.</p>"
    "<div class='chips'>";

// Shown under the chip when the current signal is weak
static const char WIFI_WEAK_NOTE[] =
    "<div role='alert' data-variant='warning' class='narrow mb-4'>"
    "Weak signal. Below " STR(WIFI_RSSI_WEAK_DBM) " dBm the connection can drop out; moving the device "
    "or the access point closer, or adding a WiFi extender, should help.</div>";

// Follows the <form> opening tag, which the handler sends with the mDNS host
static const char WIFI_PAGE_FORM[] =
    "<div data-field>"
        "<label for='ssid'>Network</label>"
        "<select id='ssid' name='ssid' required>"
            "<option value=''>Scanning...</option>"
        "</select>"
    "</div>"
    "<div data-field>"
        "<label for='password'>Password</label>"
        "<input type='password' id='password' name='password' placeholder='Network password' maxlength='64' required>"
    "</div>";

// Follows WIFI_PAGE_FORM until there is a device password
static const char WIFI_PAGE_DEVICE_PASSWORD[] =
    "<hr><p>Choose a password for this device. You will need it to change the device's settings, "
    "so keep it safe.</p>"
    NEW_PASSWORD_FIELDS;

static const char WIFI_PAGE_FORM_END[] =
    "<div class='toolbar'>"
    "<button type='submit'>Connect</button>"
    "<button type='button' id='retryScan' class='outline' hidden>Scan again</button>"
    "</div>"
    "<div id='status' role='alert' hidden></div>"
    "</form>";

static esp_err_t wifi_get_handler(httpd_req_t *req)
{
    conn_status_t conn;
    conn_status_load(&conn);
    send_page_start(req, "WiFi", PAGE_WIFI);
    send_str(req, WIFI_PAGE_HEAD);
    send_wifi_chip(req, &conn, NULL);
    send_str(req, "</div>");
    send_str(req, conn.wifi_weak ? WIFI_WEAK_NOTE : NULL);
    send_str(req, "<form id='wifiForm' class='card narrow' data-host='");
    send_str(req, wifi_get_mdns_hostname());   // generated name: no escaping needed
    send_str(req, "'>");
    send_str(req, WIFI_PAGE_FORM);
    send_str(req, web_auth_password_set() ? NULL : WIFI_PAGE_DEVICE_PASSWORD);
    send_str(req, WIFI_PAGE_FORM_END);
    send_page_script(req, "wifi", " data-scan-poll-ms='" STR(WIFI_SCAN_POLL_MS) "'"
                                  " data-rssi-weak-dbm='" STR(WIFI_RSSI_WEAK_DBM) "'");
    send_page_end(req);
    conn_status_free(&conn);
    return ESP_OK;
}

// ======================================================
// WiFi Scan Handler
// ======================================================

// The scan runs in the background so it never holds the (single-threaded)
// HTTP server for its several seconds: GET /scan starts one and answers 202,
// the page polls, and once WIFI_EVENT_SCAN_DONE has fired the next poll gets
// the results.
enum { SCAN_IDLE, SCAN_RUNNING, SCAN_DONE };
static atomic_int s_scan_state = SCAN_IDLE;
static int64_t s_scan_started_us;   // Only touched by the HTTP server task

static void scan_done_event_handler(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    int expected = SCAN_RUNNING;
    atomic_compare_exchange_strong(&s_scan_state, &expected, SCAN_DONE);
}

static esp_err_t scan_send_results(httpd_req_t *req)
{
    // Load current WiFi SSID from the driver to mark it in scan results.
    char current_ssid[33] = {0};
    wifi_config_t wifi_cfg = {0};
    if (esp_wifi_get_config(WIFI_IF_STA, &wifi_cfg) == ESP_OK) {
        strncpy(current_ssid, (char *)wifi_cfg.sta.ssid, sizeof(current_ssid) - 1);
    }
    ESP_LOGI(TAG, "Current SSID: '%s'", current_ssid);

    uint16_t ap_count = 0;
    esp_wifi_scan_get_ap_num(&ap_count);

    if (ap_count == 0) {
        send_json(req, "[]");
        return ESP_OK;
    }

    wifi_ap_record_t *ap_list = malloc(sizeof(wifi_ap_record_t) * ap_count);
    if (ap_list == NULL) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Memory allocation failed");
        return ESP_FAIL;
    }

    esp_err_t get_err = esp_wifi_scan_get_ap_records(&ap_count, ap_list);
    if (get_err != ESP_OK) {
        ESP_LOGW(TAG, "Failed to get scan results: %s", esp_err_to_name(get_err));
        free(ap_list);
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Failed to get scan results");
        return ESP_FAIL;
    }

    // Deduplicate - track unique SSIDs and their best RSSI
    typedef struct {
        char ssid[33];
        int8_t rssi;
    } unique_ap_t;

    unique_ap_t *unique_aps = malloc(sizeof(unique_ap_t) * ap_count);
    if (unique_aps == NULL) {
        free(ap_list);
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Memory allocation failed");
        return ESP_FAIL;
    }

    int unique_count = 0;
    for (int i = 0; i < ap_count; i++) {
        // Check if this SSID already exists in unique list
        bool found = false;
        for (int j = 0; j < unique_count; j++) {
            if (strcmp((char *)ap_list[i].ssid, unique_aps[j].ssid) == 0) {
                // Update RSSI if this one is stronger (less negative)
                if (ap_list[i].rssi > unique_aps[j].rssi) {
                    unique_aps[j].rssi = ap_list[i].rssi;
                }
                found = true;
                break;
            }
        }

        // If new SSID, add it
        if (!found && unique_count < ap_count) {
            strncpy(unique_aps[unique_count].ssid, (char *)ap_list[i].ssid, sizeof(unique_aps[unique_count].ssid) - 1);
            unique_aps[unique_count].ssid[32] = '\0';
            unique_aps[unique_count].rssi = ap_list[i].rssi;
            unique_count++;
        }
    }

    // Build JSON response from unique list using cJSON to correctly escape SSIDs
    cJSON *root = cJSON_CreateArray();
    if (!root) {
        free(ap_list);
        free(unique_aps);
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Memory allocation failed");
        return ESP_FAIL;
    }

    for (int i = 0; i < unique_count && i < WIFI_SCAN_MAX_RESULTS; i++) {
        bool is_current = (strcmp(unique_aps[i].ssid, current_ssid) == 0);
        ESP_LOGI(TAG, "Comparing '%s' with '%s': %s", unique_aps[i].ssid, current_ssid, is_current ? "MATCH" : "no match");
        cJSON *entry = cJSON_CreateObject();
        cJSON_AddStringToObject(entry, "ssid", unique_aps[i].ssid);
        cJSON_AddNumberToObject(entry, "rssi", unique_aps[i].rssi);
        cJSON_AddBoolToObject(entry, "current", is_current);
        cJSON_AddItemToArray(root, entry);
    }

    char *json_resp = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);

    if (!json_resp) {
        free(ap_list);
        free(unique_aps);
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "JSON serialisation failed");
        return ESP_FAIL;
    }

    send_json(req, json_resp);

    cJSON_free(json_resp);
    free(ap_list);
    free(unique_aps);
    return ESP_OK;
}

static esp_err_t scan_get_handler(httpd_req_t *req)
{
    int state = atomic_load(&s_scan_state);
    bool stale = (esp_timer_get_time() - s_scan_started_us) > (int64_t)WIFI_SCAN_MAX_AGE_MS * 1000;

    if (state == SCAN_DONE && !stale) {
        atomic_store(&s_scan_state, SCAN_IDLE);
        return scan_send_results(req);
    }

    // A scan left over from an abandoned page, or one whose done event never
    // came, is discarded and redone.
    if (state == SCAN_IDLE || stale) {
        if (state == SCAN_DONE) {
            esp_wifi_clear_ap_list();
        }

        wifi_scan_config_t scan_config = {
            .ssid = NULL,
            .bssid = NULL,
            .channel = 0,
            .show_hidden = false,
            .scan_type = WIFI_SCAN_TYPE_ACTIVE,
            .scan_time.active.min = WIFI_SCAN_TIME_MIN_MS,
            .scan_time.active.max = WIFI_SCAN_TIME_MAX_MS,
        };

        // Marked running before starting, so a fast done event isn't missed.
        atomic_store(&s_scan_state, SCAN_RUNNING);
        s_scan_started_us = esp_timer_get_time();
        esp_err_t scan_err = esp_wifi_scan_start(&scan_config, false);
        if (scan_err != ESP_OK) {
            atomic_store(&s_scan_state, SCAN_IDLE);
            ESP_LOGW(TAG, "WiFi scan failed: %s", esp_err_to_name(scan_err));
            httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "WiFi scan failed");
            return ESP_FAIL;
        }
    }

    httpd_resp_set_status(req, "202 Accepted");
    send_json(req, "{\"scanning\":true}");
    return ESP_OK;
}

// ======================================================
// WiFi Provisioning Handler
// ======================================================


// ======================================================
// Custom HTTP Handlers for Web Provisioning UI
// ======================================================

static esp_err_t provision_post_handler(httpd_req_t *req)
{
    char content[HTTP_PROVISION_BUFFER_SIZE];
    cJSON *json = recv_json(req, content, sizeof(content));
    if (!json) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid request");
        return ESP_FAIL;
    }

    char ssid[33] = {0};
    char password[65] = {0};  // Up to a 64-hex-digit raw WPA2 key
    char device_password[WEB_AUTH_PASSWORD_MAX + 2] = {0};  // One over the limit, so a longer one is refused, not cut short

    cJSON *ssid_item = cJSON_GetObjectItem(json, "ssid");
    cJSON *pass_item = cJSON_GetObjectItem(json, "password");
    cJSON *device_item = cJSON_GetObjectItem(json, "device_password");
    if (cJSON_IsString(ssid_item)) {
        strncpy(ssid, ssid_item->valuestring, sizeof(ssid) - 1);
    }
    if (cJSON_IsString(pass_item)) {
        strncpy(password, pass_item->valuestring, sizeof(password) - 1);
    }
    if (cJSON_IsString(device_item)) {
        strncpy(device_password, device_item->valuestring, sizeof(device_password) - 1);
    }
    cJSON_Delete(json);

    if (strlen(ssid) == 0) {
        send_json(req, "{\"success\":false,\"message\":\"Invalid SSID\"}");
        return ESP_OK;
    }

    // First setup: no joining a network without a device password. Once there
    // is one, only /password changes it.
    const bool first_setup = !web_auth_password_set();
    if (first_setup) {
        const char *error = web_auth_password_error(device_password);
        if (error) {
            send_json_error(req, "400 Bad Request", error);
            return ESP_OK;
        }
    }

    ESP_LOGI(TAG, "Received WiFi credentials: SSID=%s", ssid);

    // Save credentials to NVS
    esp_err_t err = wifi_credentials_save(ssid, password);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to save credentials to NVS: %s", esp_err_to_name(err));
        send_json(req, "{\"success\":false,\"message\":\"Failed to save credentials\"}");
        return ESP_OK;
    }

    if (first_setup && web_auth_set_password(device_password) != ESP_OK) {
        send_json(req, "{\"success\":false,\"message\":\"Failed to save the device password\"}");
        return ESP_OK;
    }

    ESP_LOGI(TAG, "Credentials saved to NVS successfully");

    // Send success response
    send_json(req, "{\"success\":true,\"message\":\"Saved\"}");

    // Restart device to apply new credentials
    vTaskDelay(pdMS_TO_TICKS(TASK_DELAY_MS));
    esp_restart();

    return ESP_OK;
}

// ======================================================
// Login and Device Password Handlers
// ======================================================

// Links login.js. data-next is where to go afterwards when the address has no
// ?next=: a captive-portal popup opens this page under any address, and is
// there to set up the WiFi.
static void send_login_script(httpd_req_t *req)
{
    send_page_script(req, "login", wifi_is_provisioning_active() ? " data-next='/wifi'"
                                                                 : " data-next='/'");
}

// Set, or once there is one, change the device password
static esp_err_t password_get_handler(httpd_req_t *req)
{
    const bool change = web_auth_password_set();
    send_page_start(req, "Device password", PAGE_COUNT);
    send_str(req, change
        ? "<div class='page-head'><h1>Change the device password</h1></div>"
          "<p class='lead'>This signs out every other browser.</p>"
        : "<div class='page-head'><h1>Set a device password</h1></div>"
          "<p class='lead'>It protects this device's settings, firmware updates and debug log. "
          "The dashboard and Home Assistant work without it.</p>");
    send_str(req, "<form id='passwordForm' class='card narrow'>");
    if (change) {
        send_str(req,
            "<div data-field><label for='current'>Current password</label>"
            "<input type='password' id='current' autocomplete='current-password' required></div>");
    }
    send_str(req, NEW_PASSWORD_FIELDS
        "<div class='toolbar'><button type='submit'>Save password</button></div>"
        "<p class='muted'>Keep it safe: a forgotten password can only be cleared over USB, along "
        "with every other setting.</p>"
        "<div id='status' role='alert' hidden></div></form>");
    send_login_script(req);
    send_page_end(req);
    return ESP_OK;
}

static esp_err_t login_get_handler(httpd_req_t *req)
{
    if (!web_auth_password_set()) {
        return password_get_handler(req);
    }
    send_page_start(req, "Log in", PAGE_COUNT);
    send_str(req,
        "<div class='page-head'><h1>Log in</h1></div>"
        "<form id='loginForm' class='card narrow'>"
        "<div data-field><label for='password'>Device password</label>"
        "<input type='password' id='password' autocomplete='current-password' autofocus required></div>"
        "<div class='toolbar'><button type='submit'>Log in</button></div>"
        "<p class='muted'><a href='" WEB_AUTH_README_URL "' target='_blank'>Forgotten the password?</a></p>"
        "<div id='status' role='alert' hidden></div></form>");
    send_login_script(req);
    send_page_end(req);
    return ESP_OK;
}

// Checks a password from a request, answering the request if it isn't right.
static bool check_password_or_refuse(httpd_req_t *req, const char *password)
{
    web_auth_result_t result = web_auth_check_password(password);
    if (result == WEB_AUTH_OK) {
        return true;
    }
    if (result == WEB_AUTH_LOCKED) {
        char seconds[12], message[80];
        snprintf(seconds, sizeof(seconds), "%" PRIu32, web_auth_lockout_seconds());
        snprintf(message, sizeof(message), "Too many wrong passwords. Try again in %s s", seconds);
        httpd_resp_set_hdr(req, "Retry-After", seconds);
        send_json_error(req, "429 Too Many Requests", message);
    } else {
        send_json_error(req, "401 Unauthorized", "Wrong password");
    }
    return false;
}

// Answers success, with the session cookie that logs this browser in
static esp_err_t send_logged_in(httpd_req_t *req)
{
    char cookie[WEB_AUTH_COOKIE_MAX];
    web_auth_login_cookie(cookie, sizeof(cookie));
    httpd_resp_set_hdr(req, "Set-Cookie", cookie);
    return send_json(req, "{\"success\":true}");
}

// POST /login {"password"}
static esp_err_t login_post_handler(httpd_req_t *req)
{
    char content[HTTP_LOGIN_BUFFER_SIZE];
    cJSON *json = recv_json(req, content, sizeof(content));
    if (!json) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid request");
        return ESP_FAIL;
    }
    const char *password = cJSON_GetStringValue(cJSON_GetObjectItem(json, "password"));
    if (check_password_or_refuse(req, password ? password : "")) {
        send_logged_in(req);
    }
    cJSON_Delete(json);
    return ESP_OK;
}

// POST /password {"new", "current"}: "current" only once a password is set.
// Signs out every other browser.
static esp_err_t password_post_handler(httpd_req_t *req)
{
    char content[HTTP_LOGIN_BUFFER_SIZE];
    cJSON *json = recv_json(req, content, sizeof(content));
    if (!json) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid request");
        return ESP_FAIL;
    }
    const char *new_password = cJSON_GetStringValue(cJSON_GetObjectItem(json, "new"));
    const char *current = cJSON_GetStringValue(cJSON_GetObjectItem(json, "current"));

    const char *error = web_auth_password_error(new_password);
    if (error) {
        send_json_error(req, "400 Bad Request", error);
    } else if (!web_auth_password_set() || check_password_or_refuse(req, current ? current : "")) {
        if (web_auth_set_password(new_password) == ESP_OK) {
            web_log_disconnect_all();
            send_logged_in(req);
        } else {
            send_json_error(req, "500 Internal Server Error", "Failed to save the password");
        }
    }
    cJSON_Delete(json);
    return ESP_OK;
}

// POST /logout signs this browser out; /logout?all=1 every browser.
static esp_err_t logout_post_handler(httpd_req_t *req)
{
    char query[16], val[4];
    if (httpd_req_get_url_query_str(req, query, sizeof(query)) == ESP_OK &&
        httpd_query_key_value(query, "all", val, sizeof(val)) == ESP_OK && strcmp(val, "1") == 0) {
        if (web_auth_sign_out_all() != ESP_OK) {
            send_json_error(req, "500 Internal Server Error", "Failed to sign out");
            return ESP_OK;
        }
        web_log_disconnect_all();
    }
    char cookie[WEB_AUTH_COOKIE_MAX];
    web_auth_logout_cookie(cookie, sizeof(cookie));
    httpd_resp_set_hdr(req, "Set-Cookie", cookie);
    return send_json(req, "{\"success\":true}");
}

// ======================================================
// Pool Status Handler
// ======================================================

static const seen_device_t *find_seen_device(const pool_state_t *st, uint16_t addr)
{
    for (int i = 0; i < st->num_seen_devices; i++) {
        if (addr_from_bytes(st->seen_devices[i].addr_hi, st->seen_devices[i].addr_lo) == addr) {
            return &st->seen_devices[i];
        }
    }
    return NULL;
}

// Adds "major.minor" under `key`, or null when the device (or its CMD 0x0A) hasn't been seen
static void add_fw_version(cJSON *obj, const char *key, const seen_device_t *d)
{
    if (d && d->fw_version_valid) {
        char fw_str[16];
        snprintf(fw_str, sizeof(fw_str), "%d.%d", d->fw_version_major, d->fw_version_minor);
        cJSON_AddStringToObject(obj, key, fw_str);
    } else {
        cJSON_AddNullToObject(obj, key);
    }
}

// Add one temperature sensor's reading (°C, or null when not connected) and
// its connected flag.
static void add_temp_reading(cJSON *obj, const char *key, const char *connected_key,
                             uint8_t value, bool connected)
{
    if (connected) {
        cJSON_AddNumberToObject(obj, key, value);
    } else {
        cJSON_AddNullToObject(obj, key);
    }
    cJSON_AddBoolToObject(obj, connected_key, connected);
}

static esp_err_t status_get_handler(httpd_req_t *req)
{
    const esp_app_desc_t *app_desc = esp_app_get_description();

    // A snapshot, so the JSON is built without holding the state mutex. It goes
    // on the heap: the whole state is too big to copy onto the httpd stack
    pool_state_t *state = malloc(sizeof(*state));
    if (!state) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Out of memory");
        return ESP_FAIL;
    }
    if (xSemaphoreTake(s_pool_state_mutex, pdMS_TO_TICKS(MUTEX_TIMEOUT_MS)) != pdTRUE) {
        free(state);
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Failed to acquire state mutex");
        return ESP_FAIL;
    }
    *state = s_pool_state;
    xSemaphoreGive(s_pool_state_mutex);

    cJSON *root = cJSON_CreateObject();

    // Firmware
    char compile_time[48];
    snprintf(compile_time, sizeof(compile_time), "%s %s", app_desc->date, app_desc->time);
    cJSON *firmware = cJSON_CreateObject();
    cJSON_AddStringToObject(firmware, "version",      app_desc->version);
    cJSON_AddStringToObject(firmware, "project",      app_desc->project_name);
    cJSON_AddStringToObject(firmware, "compile_time", compile_time);
    cJSON_AddStringToObject(firmware, "idf_version",  app_desc->idf_ver);
    cJSON_AddItemToObject(root, "firmware", firmware);

    // Message decode counters
    cJSON *msg_counts = cJSON_CreateObject();
    cJSON_AddNumberToObject(msg_counts, "decoded", state->messages_decoded_total);
    cJSON_AddNumberToObject(msg_counts, "unknown", state->messages_unknown_total);
    cJSON_AddItemToObject(root, "message_counts", msg_counts);

    // Frame resync counters (bridge reassembly layer; see pool_state.h)
    cJSON *resyncs = cJSON_CreateObject();
    cJSON_AddNumberToObject(resyncs, "total", state->resyncs_total);
    for (int r = 0; r < FRAMING_RESULT_COUNT; r++) {
        if (framing_result_is_resync(r)) {
            char name_buf[24];
            cJSON_AddNumberToObject(resyncs, framing_result_name(r, name_buf, sizeof(name_buf)),
                                    state->resyncs[r]);
        }
    }
    cJSON_AddItemToObject(root, "resyncs", resyncs);

    // Devices observed on the bus
    cJSON *devices = cJSON_CreateArray();
    for (int i = 0; i < state->num_seen_devices; i++) {
        const seen_device_t *d = &state->seen_devices[i];
        char addr_str[8], name_buf[16];
        snprintf(addr_str, sizeof(addr_str), "0x%02X%02X", d->addr_hi, d->addr_lo);
        const char *name = get_device_name(d->addr_hi, d->addr_lo, name_buf, sizeof(name_buf));
        cJSON *dev = cJSON_CreateObject();
        cJSON_AddStringToObject(dev, "address", addr_str);
        cJSON_AddStringToObject(dev, "name",    name);
        add_fw_version(dev, "firmware_version", d);

        // Temperatures hosted by this device — only emitted for devices that
        // have broadcast a CMD 0x16 reading. Each sensor has a value (°C,
        // whatever the display scale; null when not connected) and a
        // `_connected` flag. `temperature2` only appears for multi-sensor
        // sources (LEN 0x0E payloads).
        if (d->has_temp_sensors) {
            add_temp_reading(dev, "temperature1", "temperature1_connected",
                             d->temp1, d->temp1_connected);
            if (!d->single_sensor_source) {
                add_temp_reading(dev, "temperature2", "temperature2_connected",
                                 d->temp2, d->temp2_connected);
            }
        }

        cJSON *dev_counts = cJSON_CreateObject();
        cJSON_AddNumberToObject(dev_counts, "decoded", d->decoded_count);
        cJSON_AddNumberToObject(dev_counts, "unknown", d->unknown_count);
        cJSON_AddItemToObject(dev, "message_counts", dev_counts);
        cJSON_AddItemToArray(devices, dev);
    }
    cJSON_AddItemToObject(root, "devices", devices);

    // Temperature scale (per-heater setpoints live in the heaters[] array below;
    // current readings live per-device above).
    cJSON *temperature = cJSON_CreateObject();
    cJSON_AddStringToObject(temperature, "scale", state->temp_scale_fahrenheit ? "Fahrenheit" : "Celsius");
    cJSON_AddItemToObject(root, "temperature", temperature);

    // Heaters (configured heaters that have on/off state, heating and/or setpoints)
    cJSON *heaters_arr = cJSON_CreateArray();
    for (int i = 0; i < MAX_HEATERS; i++) {
        bool config_known;
        if (!heater_configured(state, i, &config_known)) {
            continue;
        }
        if (!state->heaters[i].valid && !state->heaters[i].heating_valid &&
            !heater_setpoint_valid(&state->heaters[i])) {
            continue;
        }
        cJSON *heater = cJSON_CreateObject();
        cJSON_AddNumberToObject(heater, "index", i);
        if (state->heaters[i].valid) {
            cJSON_AddStringToObject(heater, "state", state->heaters[i].on ? "On" : "Off");
        }
        if (state->heaters[i].heating_valid) {
            cJSON_AddBoolToObject(heater, "heating", state->heaters[i].heating);
        }
        if (state->heaters[i].gas_heater_valid) {
            const pool_heater_t *h = &state->heaters[i];
            cJSON *gs = cJSON_CreateObject();
            cJSON_AddStringToObject(gs, "status",
                h->status < HEATER_STATUS_NAME_COUNT ? HEATER_STATUS_NAMES[h->status] : "unknown");
            cJSON_AddBoolToObject(gs, "water_flow", h->water_flow_detected);
            cJSON_AddStringToObject(gs, "burner",
                h->burner_state < BURNER_STATE_NAME_COUNT ? BURNER_STATE_NAMES[h->burner_state] : "unknown");
            cJSON_AddBoolToObject(gs, "locked_out", h->locked_out);
            cJSON_AddBoolToObject(gs, "general_service_required", h->general_service_required);
            cJSON_AddBoolToObject(gs, "ignition_service_required", h->ignition_service_required);
            cJSON_AddBoolToObject(gs, "cooling_available", h->cooling_available);
            cJSON_AddItemToObject(heater, "gas_status", gs);
        }
        if (heater_setpoint_valid(&state->heaters[i])) {
            cJSON_AddNumberToObject(heater, "pool_setpoint",   state->heaters[i].pool_setpoint);
            cJSON_AddNumberToObject(heater, "spa_setpoint",    state->heaters[i].spa_setpoint);
            cJSON_AddNumberToObject(heater, "pool_setpoint_f", state->heaters[i].pool_setpoint_f);
            cJSON_AddNumberToObject(heater, "spa_setpoint_f",  state->heaters[i].spa_setpoint_f);
        }
        cJSON_AddItemToArray(heaters_arr, heater);
    }
    cJSON_AddItemToObject(root, "heaters", heaters_arr);

    // Mode
    if (state->mode_valid) {
        const char *mode_str = (state->mode == MODE_SPA) ? "Spa" :
                               (state->mode == MODE_POOL) ? "Pool" : "Unknown";
        cJSON_AddStringToObject(root, "mode", mode_str);
    } else {
        cJSON_AddNullToObject(root, "mode");
    }

    // Touchscreen's "Use separate pool and spa modes" setting (register 0x64)
    if (state->separate_pool_spa_modes_valid) {
        cJSON_AddBoolToObject(root, "separate_pool_spa_modes", state->separate_pool_spa_modes);
    } else {
        cJSON_AddNullToObject(root, "separate_pool_spa_modes");
    }

    // Number of heaters configured on the Touchscreen (registers 0xC8, 0xCC);
    // null until every heater's configuration register has been received
    int heaters_configured = 0;
    bool heaters_known = true;
    for (int i = 0; i < MAX_HEATERS; i++) {
        bool known;
        if (heater_configured(state, i, &known)) {
            heaters_configured++;
        }
        heaters_known = heaters_known && known;
    }
    if (heaters_known) {
        cJSON_AddNumberToObject(root, "heaters_configured", heaters_configured);
    } else {
        cJSON_AddNullToObject(root, "heaters_configured");
    }

    // Whether a Solar or Solar Controller channel is configured; null until
    // any channel configuration has been received
    bool any_channel = false, has_solar = false;
    for (int i = 0; i < MAX_CHANNELS; i++) {
        if (!state->channels[i].configured) continue;
        any_channel = true;
        if (state->channels[i].type == CHANNEL_TYPE_SOLAR ||
            state->channels[i].type == CHANNEL_TYPE_SOLAR_CONTROLLER) {
            has_solar = true;
        }
    }
    if (any_channel) {
        cJSON_AddBoolToObject(root, "has_solar", has_solar);
    } else {
        cJSON_AddNullToObject(root, "has_solar");
    }

    // Station signal strength; null while not connected
    wifi_ap_record_t ap_info;
    if (esp_wifi_sta_get_ap_info(&ap_info) == ESP_OK) {
        cJSON_AddNumberToObject(root, "wifi_rssi", ap_info.rssi);
    } else {
        cJSON_AddNullToObject(root, "wifi_rssi");
    }

    // Controller service mode (CMD 0x12 status bitfield, bit 1)
    if (state->service_mode_valid) {
        cJSON_AddBoolToObject(root, "service_mode", state->service_mode);
    } else {
        cJSON_AddNullToObject(root, "service_mode");
    }

    // VX 11S v3 chlorinator Safety Backwash (CMD 0x1C)
    if (state->backwash_valid) {
        cJSON_AddBoolToObject(root, "backwash", state->backwash_active);
    } else {
        cJSON_AddNullToObject(root, "backwash");
    }

    // Channels (excludes heater and light-zone channels — those appear in their own sections)
    cJSON *channels = cJSON_CreateArray();
    for (int i = 0; i < MAX_CHANNELS; i++) {
        if (!state->channels[i].configured ||
            state->channels[i].type == CHANNEL_TYPE_HEATER ||
            state->channels[i].type == CHANNEL_TYPE_SECONDARY_HEATER ||
            state->channels[i].type == CHANNEL_TYPE_LIGHT_ZONE) {
            continue;
        }
        const char *type_name  = get_channel_type_name(state->channels[i].type);
        const char *state_name = channel_state_name(state->channels[i].state);
        cJSON *ch = cJSON_CreateObject();
        cJSON_AddNumberToObject(ch, "id",    state->channels[i].id);
        cJSON_AddStringToObject(ch, "name",  state->channels[i].name[0] ? state->channels[i].name : type_name);
        cJSON_AddStringToObject(ch, "type",  type_name);
        cJSON_AddStringToObject(ch, "state", state_name);
        cJSON_AddBoolToObject(ch, "active", state->channels[i].active);
        cJSON_AddItemToArray(channels, ch);
    }
    cJSON_AddItemToObject(root, "channels", channels);

    // Lighting
    cJSON *lighting = cJSON_CreateArray();
    for (int i = 0; i < MAX_LIGHT_ZONES; i++) {
        if (!state->lighting[i].configured) continue;
        const char *state_name = off_auto_on_name(state->lighting[i].state);
        const char *color_name = (state->lighting[i].color < LIGHTING_COLOR_COUNT) ?
                                 LIGHTING_COLOR_NAMES[state->lighting[i].color] : "Unknown";
        cJSON *zone = cJSON_CreateObject();
        cJSON_AddNumberToObject(zone, "zone", state->lighting[i].zone);
        if (state->lighting[i].name_valid &&
            state->lighting[i].name_id < LIGHT_ZONE_NAME_COUNT) {
            cJSON_AddStringToObject(zone, "name", LIGHT_ZONE_NAME_TABLE[state->lighting[i].name_id]);
        } else {
            cJSON_AddNullToObject(zone, "name");
        }
        if (state->lighting[i].multicolor_valid) {
            cJSON_AddBoolToObject(zone, "multicolor", state->lighting[i].multicolor);
        } else {
            cJSON_AddNullToObject(zone, "multicolor");
        }
        cJSON_AddStringToObject(zone, "state",  state_name);
        cJSON_AddStringToObject(zone, "color",  color_name);
        cJSON_AddBoolToObject(zone,   "active", state->lighting[i].active);
        cJSON_AddItemToArray(lighting, zone);
    }
    cJSON_AddItemToObject(root, "lighting", lighting);

    // Multicolor light type (register 0xF0, slot 0x01)
    if (state->multicolor_light_type_valid) {
        char type_buf[16];
        cJSON_AddStringToObject(root, "multicolor_light_type",
                                multicolor_light_type_name(state->multicolor_light_type, type_buf, sizeof(type_buf)));
    } else {
        cJSON_AddNullToObject(root, "multicolor_light_type");
    }

    // Valves
    cJSON *valves = cJSON_CreateArray();
    for (int i = 0; i < state->num_valve_slots && i < MAX_VALVE_SLOTS; i++) {
        if (!state->valves[i].configured) continue;

        // Look up label from register_labels (reg_id 0xD0 = valve 1, 0xD1 = valve 2, ...)
        uint8_t reg_id = 0xD0 + i;
        const char *label = NULL;
        for (int j = 0; j < MAX_REGISTER_LABELS; j++) {
            if (state->register_labels[j].valid &&
                state->register_labels[j].reg_id == reg_id) {
                label = state->register_labels[j].label;
                break;
            }
        }
        char fallback[16];
        if (!label) {
            snprintf(fallback, sizeof(fallback), "Valve %d", i + 1);
            label = fallback;
        }

        const char *state_name = off_auto_on_name(state->valves[i].state);
        cJSON *valve = cJSON_CreateObject();
        cJSON_AddNumberToObject(valve, "id",     i + 1);
        cJSON_AddStringToObject(valve, "name",   label);
        cJSON_AddStringToObject(valve, "state",  state_name);
        cJSON_AddBoolToObject(valve,   "active", state->valves[i].active);
        cJSON_AddItemToArray(valves, valve);
    }
    cJSON_AddItemToObject(root, "valves", valves);

    // Favourites
    cJSON *favourites = cJSON_CreateArray();
    for (int i = 0; i < MAX_FAVOURITES; i++) {
        const favourite_t *fav = &state->favourites[i];
        if (!fav->enabled_valid || !fav->enabled) continue;
        cJSON *f = cJSON_CreateObject();
        cJSON_AddNumberToObject(f, "index", i);
        cJSON_AddStringToObject(f, "name", fav->name_valid ? fav->name : "");
        cJSON_AddItemToArray(favourites, f);
    }
    cJSON_AddItemToObject(root, "favourites", favourites);

    // Chlorinator
    cJSON *chlorinator = cJSON_CreateObject();
    if (state->ph_setpoint_valid) {
        cJSON_AddNumberToObject(chlorinator, "ph_setpoint", state->ph_setpoint / (double)CHLOR_PH_SCALE);
    } else {
        cJSON_AddNullToObject(chlorinator, "ph_setpoint");
    }
    if (state->ph_valid) {
        cJSON_AddNumberToObject(chlorinator, "ph_reading", state->ph_reading / (double)CHLOR_PH_SCALE);
    } else {
        cJSON_AddNullToObject(chlorinator, "ph_reading");
    }
    if (state->orp_setpoint_valid) {
        cJSON_AddNumberToObject(chlorinator, "orp_setpoint", state->orp_setpoint);
    } else {
        cJSON_AddNullToObject(chlorinator, "orp_setpoint");
    }
    if (state->orp_valid) {
        cJSON_AddNumberToObject(chlorinator, "orp_reading", state->orp_reading);
    } else {
        cJSON_AddNullToObject(chlorinator, "orp_reading");
    }
    if (state->chlor_output_level_valid) {
        cJSON_AddNumberToObject(chlorinator, "chlor_output_level", state->chlor_output_level);
    } else {
        cJSON_AddNullToObject(chlorinator, "chlor_output_level");
    }
    // Chlorinator statistics, under the same keys as the MQTT chlorinator state
    for (int i = 0; i < CHLOR_STAT_COUNT; i++) {
        const char *key = mqtt_chlor_stat_key((chlor_stat_t)i);
        if (!state->chlor_stats_valid[i]) {
            cJSON_AddNullToObject(chlorinator, key);
        } else if (chlor_stat_is_ph((chlor_stat_t)i)) {
            cJSON_AddNumberToObject(chlorinator, key, state->chlor_stats[i] / (double)CHLOR_PH_SCALE);
        } else {
            cJSON_AddNumberToObject(chlorinator, key, state->chlor_stats[i]);
        }
    }
    if (state->chlor_cell_running_valid) {
        cJSON_AddBoolToObject(chlorinator, "cell_running", state->chlor_cell_running);
    } else {
        cJSON_AddNullToObject(chlorinator, "cell_running");
    }
    cJSON_AddItemToObject(root, "chlorinator", chlorinator);

    // Internet Gateway
    cJSON *gateway = cJSON_CreateObject();
    if (state->serial_number_valid) {
        cJSON_AddNumberToObject(gateway, "serial_number", (double)state->serial_number);
    } else {
        cJSON_AddNullToObject(gateway, "serial_number");
    }
    add_fw_version(gateway, "firmware_version", find_seen_device(state, ADDR_INTERNET_GATEWAY));
    static const char *const GATEWAY_IFACE_KEYS[MAX_GATEWAY_IFACES] = {
        [GATEWAY_IFACE_WIRED] = "wired",
        [GATEWAY_IFACE_WIFI]  = "wifi",
    };
    for (int i = 0; i < MAX_GATEWAY_IFACES; i++) {
        const gateway_iface_t *gw = &state->gateway_ifaces[i];
        if (gw->valid) {
            char ip_str[16];
            snprintf(ip_str, sizeof(ip_str), "%d.%d.%d.%d",
                     gw->ip[0], gw->ip[1], gw->ip[2], gw->ip[3]);
            cJSON *iface = cJSON_CreateObject();
            cJSON_AddStringToObject(iface, "ip",           ip_str);
            cJSON_AddNumberToObject(iface, "signal_level", gw->signal_level);
            cJSON_AddBoolToObject(iface,   "enabled",      gw->enabled);
            cJSON_AddBoolToObject(iface,   "initialized",  gw->initialized);
            cJSON_AddBoolToObject(iface,   "linked",       gw->linked);
            cJSON_AddItemToObject(gateway, GATEWAY_IFACE_KEYS[i], iface);
        } else {
            cJSON_AddNullToObject(gateway, GATEWAY_IFACE_KEYS[i]);
        }
    }
    if (state->gateway_comms_status_valid) {
        cJSON_AddNumberToObject(gateway, "comms_status", state->gateway_comms_status);
        cJSON_AddStringToObject(gateway, "comms_status_text",
                                get_gateway_comms_status_text(state->gateway_comms_status));
    } else {
        cJSON_AddNullToObject(gateway, "comms_status");
        cJSON_AddNullToObject(gateway, "comms_status_text");
    }
    cJSON_AddItemToObject(root, "internet_gateway", gateway);

    // Touchscreen
    cJSON *touchscreen = cJSON_CreateObject();
    add_fw_version(touchscreen, "version", find_seen_device(state, ADDR_TOUCHSCREEN));
    cJSON_AddNumberToObject(touchscreen, "num_channels", state->num_channels);
    cJSON_AddItemToObject(root, "touchscreen", touchscreen);

    // Timers (only non-empty entries)
    cJSON *timers = cJSON_CreateArray();
    for (int i = 0; i < MAX_TIMERS; i++) {
        timer_state_t *t = &state->timers[i];
        if (!t->valid) continue;
        if (t->days == 0 && t->start_hour == 0 && t->start_minute == 0 &&
            t->stop_hour == 0 && t->stop_minute == 0) continue;

        char start_str[9], stop_str[9];
        snprintf(start_str, sizeof(start_str), "%02d:%02d", t->start_hour, t->start_minute);
        snprintf(stop_str,  sizeof(stop_str),  "%02d:%02d", t->stop_hour,  t->stop_minute);

        char days_str[8];
        const char day_chars[] = "MTWTFSS";
        for (int d = 0; d < 7; d++) {
            days_str[d] = (t->days & (1 << d)) ? day_chars[d] : '-';
        }
        days_str[7] = '\0';

        cJSON *timer = cJSON_CreateObject();
        cJSON_AddNumberToObject(timer, "num",   t->timer_num);
        cJSON_AddStringToObject(timer, "start", start_str);
        cJSON_AddStringToObject(timer, "stop",  stop_str);
        cJSON_AddStringToObject(timer, "days",  days_str);
        cJSON_AddItemToArray(timers, timer);
    }
    cJSON_AddItemToObject(root, "timers", timers);

    // Pump
    cJSON *pump = cJSON_CreateObject();
    if (state->pump_speed_valid) {
        cJSON_AddNumberToObject(pump, "speed_rpm", state->pump_speed);
    } else {
        cJSON_AddNullToObject(pump, "speed_rpm");
    }
    if (state->pump_power_watts_valid) {
        cJSON_AddNumberToObject(pump, "power_watts", state->pump_power_watts);
    } else {
        cJSON_AddNullToObject(pump, "power_watts");
    }
    cJSON_AddItemToObject(root, "pump", pump);

    // Memory
    char free_heap_str[24], min_free_heap_str[24];
    uint32_t free_heap     = esp_get_free_heap_size();
    uint32_t min_free_heap = esp_get_minimum_free_heap_size();
    snprintf(free_heap_str,     sizeof(free_heap_str),     "%lu.%lu KB",
             (unsigned long)(free_heap / 1024),     (unsigned long)((free_heap % 1024) * 10 / 1024));
    snprintf(min_free_heap_str, sizeof(min_free_heap_str), "%lu.%lu KB",
             (unsigned long)(min_free_heap / 1024), (unsigned long)((min_free_heap % 1024) * 10 / 1024));
    cJSON *memory = cJSON_CreateObject();
    cJSON_AddStringToObject(memory, "free_heap",     free_heap_str);
    cJSON_AddStringToObject(memory, "min_free_heap", min_free_heap_str);
    cJSON_AddItemToObject(root, "memory", memory);

    // Timestamps
    uint64_t current_tick_ms = (uint64_t)xTaskGetTickCount() * portTICK_PERIOD_MS;
    cJSON_AddNumberToObject(root, "last_update_ms", (double)state->last_update_ms);
    cJSON_AddNumberToObject(root, "current_ms",     (double)current_tick_ms);

    time_t now = time(NULL);
    char time_str[32];
    if (!clock_is_set(now)) {
        snprintf(time_str, sizeof(time_str), "NTP not synced");
    } else {
        struct tm *tm_info = gmtime(&now);
        strftime(time_str, sizeof(time_str), "%Y-%m-%d %H:%M:%S UTC", tm_info);
    }
    cJSON_AddStringToObject(root, "current_time", time_str);

    // Ages are taken in uint32 ms, the width the decoder stamps them in, so
    // they stay right when the millisecond count wraps
    uint32_t now_ms = (uint32_t)current_tick_ms;

    // The Touchscreen's clock as last broadcast (CMD 0xFD, sent as each
    // minute starts), and how long ago, so a client can bring it up to date
    if (state->controller_time_valid) {
        cJSON *clock = cJSON_CreateObject();
        cJSON_AddNumberToObject(clock, "hours",       state->controller_hours);
        cJSON_AddNumberToObject(clock, "minutes",     state->controller_minutes);
        cJSON_AddNumberToObject(clock, "day_of_week", state->controller_day_of_week);
        cJSON_AddNumberToObject(clock, "age_ms",      now_ms - state->controller_time_ms);
        cJSON_AddItemToObject(root, "controller_clock", clock);
    }

    char age_str[32];
    if (state->last_update_ms == 0) {
        snprintf(age_str, sizeof(age_str), "Never");
        cJSON_AddNullToObject(root, "last_update_age_s");
    } else {
        uint32_t elapsed_sec = (now_ms - state->last_update_ms) / 1000;
        cJSON_AddNumberToObject(root, "last_update_age_s", elapsed_sec);
        if (elapsed_sec < 60) {
            snprintf(age_str, sizeof(age_str), "%lus ago", (unsigned long)elapsed_sec);
        } else if (elapsed_sec < 3600) {
            snprintf(age_str, sizeof(age_str), "%lum %lus ago",
                     (unsigned long)(elapsed_sec / 60), (unsigned long)(elapsed_sec % 60));
        } else {
            snprintf(age_str, sizeof(age_str), "%luh %lum ago",
                     (unsigned long)(elapsed_sec / 3600), (unsigned long)((elapsed_sec % 3600) / 60));
        }
    }
    cJSON_AddStringToObject(root, "time_since_last_update", age_str);

    free(state);

    char *json_resp = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);

    if (!json_resp) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "JSON serialisation failed");
        return ESP_FAIL;
    }

    send_json(req, json_resp);

    cJSON_free(json_resp);
    return ESP_OK;
}

// ======================================================
// Status JSON Page Handler
// ======================================================

static const char STATUS_VIEW_PAGE[] =
    "<div class='page-head'><h1>Status JSON</h1>"
    "<div class='actions'>"
    "<button type='button' id='copy-btn' class='outline'><i class='i i-copy' aria-hidden='true'></i><span>Copy</span></button>"
    "<a href='/status' id='dl-json' class='button outline' download><i class='i i-download' aria-hidden='true'></i>Download</a>"
    "</div></div>"
    "<p id='time-info' class='lead' hidden></p>"
    "<div id='status-error' role='alert' data-variant='danger' hidden></div>"
    "<pre class='json'><code id='status-content'>Loading status...</code></pre>";

static esp_err_t status_view_get_handler(httpd_req_t *req)
{
    return send_static_page(req, "Status JSON", PAGE_STATUS, STATUS_VIEW_PAGE, "status", NULL);
}

// ======================================================
// MQTT Configuration Handlers
// ======================================================

static esp_err_t mqtt_config_get_handler(httpd_req_t *req)
{
    mqtt_config_t config = {0};
    mqtt_load_config(&config);

    int display_port = config.port > 0 ? config.port : MQTT_DEFAULT_PORT;

    const char *html_start =
        "<div class='page-head'><h1>MQTT</h1></div>"
        "<p class='lead'>Publish pool state to an MQTT broker, with Home Assistant discovery. "
        "Saving restarts the device.</p>"
        "<form id='mqttForm' class='card narrow'>";

    char *broker_esc   = html_escape(config.broker);
    char *username_esc = html_escape(config.username);
    const char *broker_val   = broker_esc   ? broker_esc   : "";
    const char *username_val = username_esc ? username_esc : "";
    const char *pw_placeholder = strlen(config.password) > 0
        ? "Leave empty to keep current password" : "Leave empty if not required";
    const char *pw_hint = strlen(config.password) > 0
        ? "<p data-hint>Changing the broker or port clears the saved password, so enter it again.</p>" : "";
    static const char html_fields_fmt[] =
        "<div data-field>"
            "<label class='switch-row'><input type='checkbox' id='enabled' role='switch' name='enabled'%s> Enable MQTT</label>"
        "</div>"
        "<div data-field>"
            "<label for='broker'>Broker host or IP</label>"
            "<input type='text' id='broker' name='broker' value='%s' placeholder='mqtt.example.com'>"
        "</div>"
        "<div data-field>"
            "<label for='port'>Port</label>"
            "<input type='number' id='port' name='port' value='%d' min='1' max='65535'>"
        "</div>"
        "<div data-field>"
            "<label for='username'>Username <small>(optional)</small></label>"
            "<input type='text' id='username' name='username' value='%s' placeholder='Leave empty if not required'>"
        "</div>"
        "<div data-field>"
            "<label for='password'>Password <small>(optional)</small></label>"
            "<input type='password' id='password' name='password' placeholder='%s'>"
            "%s"
        "</div>";
    int html_fields_len = snprintf(NULL, 0, html_fields_fmt,
        config.enabled ? " checked" : "",
        broker_val, display_port, username_val, pw_placeholder, pw_hint);
    char *html_fields = (html_fields_len > 0) ? malloc((size_t)html_fields_len + 1) : NULL;
    if (html_fields) {
        snprintf(html_fields, (size_t)html_fields_len + 1, html_fields_fmt,
            config.enabled ? " checked" : "",
            broker_val, display_port, username_val, pw_placeholder, pw_hint);
    }
    free(username_esc);
    free(broker_esc);

    const char *html_end =
        "<button type='submit'>Save</button>"
        "<div id='status' role='alert' hidden class='mt-4'></div>"
        "</form>";

    send_page_start(req, "MQTT", PAGE_MQTT);
    send_str(req, html_start);
    send_str(req, html_fields);
    send_str(req, html_end);
    send_page_script(req, "mqtt", NULL);
    send_page_end(req);
    free(html_fields);

    return ESP_OK;
}

static esp_err_t mqtt_config_post_handler(httpd_req_t *req)
{
    char content[HTTP_MQTT_CONFIG_BUFFER_SIZE];
    int ret = httpd_req_recv(req, content, sizeof(content) - 1);
    if (ret <= 0) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid request");
        return ESP_FAIL;
    }
    content[ret] = '\0';

    // Load existing config first (to preserve password if not changed)
    mqtt_config_t config = {0};
    mqtt_load_config(&config);

    // If no existing port, default to MQTT_DEFAULT_PORT
    if (config.port == 0) {
        config.port = MQTT_DEFAULT_PORT;
    }
    const mqtt_config_t saved = config;

    cJSON *json = cJSON_Parse(content);
    if (!cJSON_IsObject(json)) {
        cJSON_Delete(json);
        send_json(req, "{\"success\":false,\"message\":\"Invalid request\"}");
        return ESP_OK;
    }

    cJSON *enabled_item  = cJSON_GetObjectItem(json, "enabled");
    cJSON *broker_item   = cJSON_GetObjectItem(json, "broker");
    cJSON *port_item     = cJSON_GetObjectItem(json, "port");
    cJSON *username_item = cJSON_GetObjectItem(json, "username");
    cJSON *password_item = cJSON_GetObjectItem(json, "password");

    if (cJSON_IsBool(enabled_item)) {
        config.enabled = cJSON_IsTrue(enabled_item);
    }
    if (cJSON_IsString(broker_item) && broker_item->valuestring) {
        strncpy(config.broker, broker_item->valuestring, sizeof(config.broker) - 1);
    }
    if (cJSON_IsNumber(port_item)) {
        config.port = (uint16_t)port_item->valueint;
    }
    if (cJSON_IsString(username_item) && username_item->valuestring) {
        strncpy(config.username, username_item->valuestring, sizeof(config.username) - 1);
    }
    // An empty password keeps the saved one, but only for the same broker:
    // sending it to a different one would disclose it.
    if (cJSON_IsString(password_item) && password_item->valuestring &&
        password_item->valuestring[0] != '\0') {
        strncpy(config.password, password_item->valuestring, sizeof(config.password) - 1);
    } else if (strcmp(config.broker, saved.broker) != 0 || config.port != saved.port) {
        config.password[0] = '\0';
    }
    cJSON_Delete(json);

    ESP_LOGI(TAG, "Received MQTT config: enabled=%d, broker=%s, port=%d",
             config.enabled, config.broker, config.port);

    // Save configuration
    esp_err_t err = mqtt_save_config(&config);
    if (err != ESP_OK) {
        send_json(req, "{\"success\":false,\"message\":\"Failed to save config\"}");
        return ESP_OK;
    }

    // Send success response
    send_json(req, "{\"success\":true,\"message\":\"Saved\"}");

    // Restart device to apply new MQTT config
    vTaskDelay(pdMS_TO_TICKS(TASK_DELAY_MS));
    esp_restart();

    return ESP_OK;
}

// ======================================================
// OTA Update Handlers
// ======================================================

// Send one settings switch with its description, a status box (<id>Status)
// and the bindToggle() call that POSTs <url>?enabled=0|1 on change. Sent as
// fixed chunks around the " checked" attribute, so there is no buffer to size
// and nothing to truncate. The arguments are inserted unescaped, so pass only
// fixed strings. desc_html is a <p> shown under the switch.
static void send_settings_toggle(httpd_req_t *req, const char *id, const char *url,
                                 const char *label, bool checked, const char *desc_html)
{
    const char *parts[] = {
        "<label class='switch-row'><input type='checkbox' role='switch' id='", id, "'",
        checked ? " checked" : "", "> ", label, "</label>",
        desc_html,
        "<div id='", id, "Status' role='alert' hidden class='mt-2'></div>"
        "<script>bindToggle('", id, "','", url, "');</script>",
    };
    for (size_t i = 0; i < sizeof(parts) / sizeof(parts[0]); i++) {
        send_str(req, parts[i]);
    }
}

static const char FIRMWARE_PAGE_GITHUB[] =
    "</dl></section>"

    // ---- Update from GitHub -------------------------------------------
    "<section class='card'><h2><i class='i i-download' aria-hidden='true'></i>Update from GitHub</h2>"
    "<div id='ghStatus' role='alert'>Checking for the latest release&hellip;</div>"
    "<progress id='ghProgress' value='0' max='100' hidden class='mt-2'></progress>"
    "<div class='toolbar mt-4'>"
    "<select id='ghVersion' hidden aria-label='Version to install' style='flex:1;min-width:10rem;margin:0'></select>"
    "<button type='button' id='ghInstall' hidden>Install</button>"
    "<button type='button' id='ghCheck' class='outline'>Check now</button>"
    "</div>"
    "<hr>";

static const char FIRMWARE_AUTO_CHECK_DESC[] =
    "<p>Checks GitHub every 12 hours. You can still check by hand when this is off.</p>";

static const char FIRMWARE_PAGE_TAIL[] =
    "</section>"

    // ---- Manual upload -------------------------------------------------
    "<section class='card'><h2><i class='i i-upload' aria-hidden='true'></i>Upload a file</h2>"
    "<form id='updateForm'>"
    "<label class='dropzone' id='dropzone'>"
    "<input type='file' id='firmware' name='firmware' accept='.bin' required>"
    "<i class='i i-upload' aria-hidden='true'></i><span id='dropText'>Drop a firmware .bin here or choose a file</span>"
    "</label>"
    "<div class='toolbar mt-4'><button type='submit'>Upload and update</button></div>"
    "<div id='status' role='alert' hidden></div>"
    "<progress id='progressBar' value='0' max='100' hidden class='mt-4'></progress>"
    "<p id='progressText' hidden class='text-center mt-2 small muted'></p>"
    "</form>"
    "</section>"
    "<p class='small muted'><i class='i i-alert' aria-hidden='true'></i> "
    "Installing an update restarts the device. Keep it powered until this page reloads.</p>"
    "</div>";

static esp_err_t update_get_handler(httpd_req_t *req)
{
    const esp_app_desc_t *app_desc = esp_app_get_description();
    const esp_partition_t *running = esp_ota_get_running_partition();
    const esp_partition_t *update_partition = esp_ota_get_next_update_partition(NULL);

    send_page_start(req, "Firmware", PAGE_FIRMWARE);
    send_str(req, "<div class='page-head'><h1>Firmware</h1></div>"
                  "<div class='stack' style='max-width:44rem'>"
                  "<section class='card'><h2>Installed</h2><dl class='kv'>");
    send_kv(req, "Version", app_desc->version);
    send_kv(req, "Running from", running->label);
    send_kv(req, "Next update to", update_partition ? update_partition->label : "unknown");
    send_str(req, FIRMWARE_PAGE_GITHUB);
    send_settings_toggle(req, "autoCheck", "/update/auto_check",
                         "Check for new releases automatically",
                         firmware_update_get_auto_check(), FIRMWARE_AUTO_CHECK_DESC);
    send_str(req, FIRMWARE_PAGE_TAIL);
    send_page_script(req, "firmware", NULL);
    send_page_end(req);
    return ESP_OK;
}

// Every app image starts with these: the app description is the first thing in
// its first segment
#define FIRMWARE_APP_DESC_OFFSET (sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t))
#define FIRMWARE_HEADER_LEN      (FIRMWARE_APP_DESC_OFFSET + sizeof(esp_app_desc_t))
_Static_assert(FIRMWARE_HEADER_LEN <= HTTP_OTA_BUFFER_SIZE, "The firmware header must fit the upload buffer");

// Check the first FIRMWARE_HEADER_LEN bytes of an upload. Returns NULL for an
// app image for this chip, or what is wrong. This only catches the wrong file:
// esp_ota_end() validates the whole image.
static const char *firmware_header_error(const char *data)
{
    const esp_image_header_t *image = (const esp_image_header_t *)data;
    const esp_app_desc_t *app = (const esp_app_desc_t *)(data + FIRMWARE_APP_DESC_OFFSET);

    if (image->magic != ESP_IMAGE_HEADER_MAGIC) {
        return "Not a firmware file";
    }
    if (image->chip_id != CONFIG_IDF_FIRMWARE_CHIP_ID) {
        return "Firmware is for a different chip";
    }
    // The release's full image starts with the bootloader, which has none
    if (app->magic_word != ESP_APP_DESC_MAGIC_WORD) {
        return "Not an update image - use the release's update file, not the full one";
    }
    return NULL;
}

// Write the uploaded image to the other OTA slot and select it for the next
// boot. The caller has checked the size and holds the update lock. On failure,
// sends the error and returns ESP_FAIL, which closes the connection.
static esp_err_t receive_firmware(httpd_req_t *req)
{
    esp_ota_handle_t ota_handle = 0;
    const esp_partition_t *update_partition = NULL;
    const esp_partition_t *configured = esp_ota_get_boot_partition();
    const esp_partition_t *running = esp_ota_get_running_partition();

    ESP_LOGI(TAG, "OTA Update started - Content-Length: %d bytes", req->content_len);
    ESP_LOGI(TAG, "Running partition: %s at offset 0x%lx", running->label, running->address);

    // Log content type for debugging
    char content_type[64] = {0};
    if (httpd_req_get_hdr_value_str(req, "Content-Type", content_type, sizeof(content_type)) == ESP_OK) {
        ESP_LOGI(TAG, "Content-Type: %s", content_type);
    }

    if (configured != running) {
        ESP_LOGW(TAG, "Configured boot partition != running partition");
    }

    update_partition = esp_ota_get_next_update_partition(NULL);
    if (update_partition == NULL) {
        ESP_LOGE(TAG, "No OTA partition found");
        send_json(req, "{\"success\":false,\"message\":\"No OTA partition configured\"}");
        return ESP_FAIL;
    }
    ESP_LOGI(TAG, "Writing to partition: %s at offset 0x%lx", update_partition->label, update_partition->address);

    // Read and write firmware data. ota_handle stays 0, which esp_ota_abort()
    // ignores, until the header has been checked.
    esp_err_t err;
    const size_t buf_size = HTTP_OTA_BUFFER_SIZE;
    char *buf = malloc(buf_size);
    if (buf == NULL) {
        send_json(req, "{\"success\":false,\"message\":\"Memory allocation failed\"}");
        return ESP_FAIL;
    }

    int remaining = req->content_len;
    int received = 0;
    size_t buffered = 0;   // Bytes in buf not yet written
    ESP_LOGI(TAG, "Firmware size: %d bytes", remaining);

    // Socket timeouts are retried, but only until the upload deadline, which
    // also stops a client that keeps sending slowly, so neither can hold the
    // (single) HTTP server task forever
    const int64_t deadline_us = esp_timer_get_time() + (int64_t)OTA_UPLOAD_TIMEOUT_MS * 1000;

    while (remaining > 0) {
        if (esp_timer_get_time() >= deadline_us) {
            ESP_LOGE(TAG, "Firmware upload timed out after %d/%d bytes", received, req->content_len);
            free(buf);
            esp_ota_abort(ota_handle);
            send_json(req, "{\"success\":false,\"message\":\"Upload timed out\"}");
            return ESP_FAIL;
        }
        size_t recv_size = MIN((size_t)remaining, buf_size - buffered);
        int recv_len = httpd_req_recv(req, buf + buffered, recv_size);
        if (recv_len == HTTPD_SOCK_ERR_TIMEOUT) {
            continue;
        }
        // 0 means the client closed the connection mid-upload
        if (recv_len <= 0) {
            ESP_LOGE(TAG, "Firmware receive failed (%d) after %d/%d bytes",
                     recv_len, received, req->content_len);
            free(buf);
            esp_ota_abort(ota_handle);
            send_json(req, "{\"success\":false,\"message\":\"Receive failed\"}");
            return ESP_FAIL;
        }

        received += recv_len;
        remaining -= recv_len;
        buffered += recv_len;

        // Check the header before esp_ota_begin(), which erases the slot
        // holding the previous firmware
        if (ota_handle == 0) {
            if (buffered < FIRMWARE_HEADER_LEN) {
                continue;
            }
            const char *problem = firmware_header_error(buf);
            if (problem) {
                ESP_LOGE(TAG, "Upload refused: %s", problem);
                free(buf);
                char resp[128];
                snprintf(resp, sizeof(resp), "{\"success\":false,\"message\":\"%s\"}", problem);
                send_json(req, resp);
                return ESP_FAIL;
            }
            err = esp_ota_begin(update_partition, OTA_SIZE_UNKNOWN, &ota_handle);
            if (err != ESP_OK) {
                ESP_LOGE(TAG, "esp_ota_begin failed: %s", esp_err_to_name(err));
                free(buf);
                send_json(req, "{\"success\":false,\"message\":\"OTA begin failed\"}");
                return ESP_FAIL;
            }
        }

        err = esp_ota_write(ota_handle, buf, buffered);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "esp_ota_write failed: %s", esp_err_to_name(err));
            free(buf);
            esp_ota_abort(ota_handle);
            send_json(req, "{\"success\":false,\"message\":\"OTA write failed\"}");
            return ESP_FAIL;
        }
        buffered = 0;

        // Log progress
        if (received % (100 * 1024) == 0 || remaining == 0) {
            ESP_LOGI(TAG, "Written %d/%d bytes (%.1f%%)", received, req->content_len,
                     100.0 * received / req->content_len);
        }
    }

    free(buf);

    // Finish OTA update
    err = esp_ota_end(ota_handle);
    if (err != ESP_OK) {
        if (err == ESP_ERR_OTA_VALIDATE_FAILED) {
            ESP_LOGE(TAG, "Image validation failed, image is corrupted");
            send_json(req, "{\"success\":false,\"message\":\"Image validation failed\"}");
        } else {
            ESP_LOGE(TAG, "esp_ota_end failed: %s", esp_err_to_name(err));
            send_json(req, "{\"success\":false,\"message\":\"OTA end failed\"}");
        }
        return ESP_FAIL;
    }

    // Set boot partition
    err = esp_ota_set_boot_partition(update_partition);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_set_boot_partition failed: %s", esp_err_to_name(err));
        send_json(req, "{\"success\":false,\"message\":\"Failed to set boot partition\"}");
        return ESP_FAIL;
    }

    ESP_LOGI(TAG, "OTA update successful!");
    return ESP_OK;
}

static esp_err_t update_post_handler(httpd_req_t *req)
{
    // Checked before anything is erased: the other slot holds the previous
    // firmware, which a bad request shouldn't cost
    if (req->content_len < FIRMWARE_HEADER_LEN || req->content_len > OTA_MAX_FIRMWARE_SIZE) {
        ESP_LOGE(TAG, "Invalid firmware size: %zu (must be %zu–%d bytes)",
                 req->content_len, FIRMWARE_HEADER_LEN, OTA_MAX_FIRMWARE_SIZE);
        send_json(req, "{\"success\":false,\"message\":\"Invalid firmware size\"}");
        return ESP_FAIL;
    }

    if (!firmware_update_lock()) {
        ESP_LOGW(TAG, "Upload refused: an update or release check is already running");
        send_json(req, "{\"success\":false,\"message\":\"An update or release check is already running\"}");
        return ESP_FAIL;
    }
    esp_err_t err = receive_firmware(req);
    if (err != ESP_OK) {
        firmware_update_unlock();
        return err;
    }

    // Keep the lock until the restart, so nothing overwrites the new image
    send_json(req, "{\"success\":true,\"message\":\"Update installed\"}");

    // Restart after a delay
    vTaskDelay(pdMS_TO_TICKS(OTA_REBOOT_DELAY_MS));
    esp_restart();

    return ESP_OK;
}

// ======================================================
// GitHub Update Handlers
// ======================================================

static const char *fw_state_str(fw_update_state_t state)
{
    switch (state) {
        case FW_UPDATE_STATE_CHECKING:    return "checking";
        case FW_UPDATE_STATE_DOWNLOADING: return "downloading";
        case FW_UPDATE_STATE_SUCCESS:     return "success";
        case FW_UPDATE_STATE_ERROR:       return "error";
        case FW_UPDATE_STATE_IDLE:
        default:                          return "idle";
    }
}

// GET /update/check[?refresh=1] — return current GitHub update status as JSON.
// With ?refresh=1, first ask the background task to re-query GitHub, the same
// path the HA button takes. The reply then reads "checking", and the page
// polls until the result arrives, so the GitHub request never holds up the
// web server.
static esp_err_t update_check_handler(httpd_req_t *req)
{
    char query[32];
    if (httpd_req_get_url_query_str(req, query, sizeof(query)) == ESP_OK) {
        char val[8];
        if (httpd_query_key_value(query, "refresh", val, sizeof(val)) == ESP_OK &&
            strcmp(val, "1") == 0) {
            firmware_update_request_check();
        }
    }

    fw_update_status_t st;
    firmware_update_get_status(&st);

    cJSON *root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "state", fw_state_str(st.state));
    cJSON_AddStringToObject(root, "installed", st.installed_version);
    cJSON_AddStringToObject(root, "latest", st.latest_version);
    cJSON_AddStringToObject(root, "release_url", st.release_url);
    cJSON_AddBoolToObject(root, "checked", st.checked);
    cJSON_AddBoolToObject(root, "update_available", st.update_available);
    cJSON_AddNumberToObject(root, "progress", st.progress_pct);
    cJSON_AddStringToObject(root, "error", st.last_error);

    // Recent releases, newest first, so the UI can offer installing or
    // rolling back to a specific version. prerelease[i] flags versions[i] as
    // a release candidate, offered as "latest" only to an installed one.
    cJSON *versions = cJSON_CreateArray();
    cJSON *prerelease = cJSON_CreateArray();
    for (int i = 0; i < st.version_count && i < FW_UPDATE_MAX_VERSIONS; i++) {
        cJSON_AddItemToArray(versions, cJSON_CreateString(st.versions[i]));
        cJSON_AddItemToArray(prerelease,
                             cJSON_CreateBool(firmware_version_is_prerelease(st.versions[i])));
    }
    cJSON_AddItemToObject(root, "versions", versions);
    cJSON_AddItemToObject(root, "prerelease", prerelease);

    char *json = cJSON_PrintUnformatted(root);
    send_json(req, json ? json : "{}");
    cJSON_free(json);
    cJSON_Delete(root);
    return ESP_OK;
}

// POST /update/github[?version=<tag>] — start an OTA install of a GitHub
// release. Without a version, the latest release is installed; a version must
// be one of the recent releases reported by /update/check.
static esp_err_t update_github_post_handler(httpd_req_t *req)
{
    char version[FW_UPDATE_VERSION_LEN] = {0};
    char query[96];
    if (httpd_req_get_url_query_str(req, query, sizeof(query)) == ESP_OK) {
        httpd_query_key_value(query, "version", version, sizeof(version));
    }

    esp_err_t err = firmware_update_start_install(version[0] ? version : NULL);
    if (err == ESP_OK) {
        send_json(req, "{\"success\":true,\"message\":\"Update started\"}");
    } else if (err == ESP_ERR_NOT_FOUND) {
        send_json(req, "{\"success\":false,\"message\":\"Unknown release version\"}");
    } else {
        send_json(req, "{\"success\":false,\"message\":\"No release available or an update is already running\"}");
    }
    return ESP_OK;
}

// Shared by the update page's settings checkboxes: POST <uri>?enabled=0|1.
// Applies the value with `set`, then replies with what `get` reports, so the
// page can show the setting now in force.
static esp_err_t toggle_post(httpd_req_t *req, void (*set)(bool), bool (*get)(void))
{
    char query[32];
    char val[4];
    if (httpd_req_get_url_query_str(req, query, sizeof(query)) != ESP_OK ||
        httpd_query_key_value(query, "enabled", val, sizeof(val)) != ESP_OK ||
        (strcmp(val, "0") != 0 && strcmp(val, "1") != 0)) {
        httpd_resp_set_status(req, "400 Bad Request");
        send_json(req, "{\"success\":false,\"message\":\"enabled must be 0 or 1\"}");
        return ESP_OK;
    }

    set(val[0] == '1');
    send_json(req, get() ? "{\"success\":true,\"enabled\":true}"
                         : "{\"success\":true,\"enabled\":false}");
    return ESP_OK;
}

// POST /update/auto_check?enabled=0|1 — turn the 12-hourly release check on or off.
static esp_err_t update_auto_check_post_handler(httpd_req_t *req)
{
    return toggle_post(req, firmware_update_set_auto_check, firmware_update_get_auto_check);
}

// Turning usage reporting off also has the server delete this install's rows;
// waking the check task sends that request now rather than at the next
// 12-hourly run.
static void set_usage_report(bool enabled)
{
    usage_report_set_enabled(enabled);
    if (!enabled) {
        firmware_update_wake();
    }
}

// POST /usage_report?enabled=0|1 — turn anonymous usage reporting on or off.
static esp_err_t usage_report_post_handler(httpd_req_t *req)
{
    return toggle_post(req, set_usage_report, usage_report_get_enabled);
}

// The mDNS advert follows the server, so the bridge is only discoverable
// while it accepts connections.
static void set_tcp_bridge(bool enabled)
{
    tcp_bridge_set_enabled(enabled);
    wifi_mdns_set_bridge_advertised(enabled);
}

// POST /tcp_bridge?enabled=0|1 — turn the TCP bridge server on or off.
static esp_err_t tcp_bridge_post_handler(httpd_req_t *req)
{
    return toggle_post(req, set_tcp_bridge, tcp_bridge_get_enabled);
}

// POST /reboot — restart the device.
static esp_err_t reboot_post_handler(httpd_req_t *req)
{
    ESP_LOGI(TAG, "Reboot requested via web UI");

    send_json(req, "{\"success\":true,\"message\":\"Restarting\"}");

    vTaskDelay(pdMS_TO_TICKS(TASK_DELAY_MS));
    esp_restart();

    return ESP_OK;
}

// POST /ha-reset — clear this device's retained Home Assistant discovery
// configs and restart, so HA re-creates the entities under the current
// entity_id scheme. The device is unreachable from here on, same as /reboot.
static esp_err_t ha_reset_post_handler(httpd_req_t *req)
{
    ESP_LOGI(TAG, "Home Assistant entity reset requested via web UI");

    if (!mqtt_discovery_reset_start()) {
        send_json(req, "{\"success\":false,\"message\":\"MQTT is not connected\"}");
        return ESP_OK;
    }

    send_json(req, "{\"success\":true,\"message\":\"Resetting entities...\"}");
    return ESP_OK;
}

// ======================================================
// Unknown Messages Handlers
// ======================================================

static esp_err_t unknown_msgs_json_handler(httpd_req_t *req)
{
    locked_unknown_buffer_t locked = unknown_buffer_lock_for_read();
    const int count = locked.count;
    const unknown_entry_t *snap = locked.entries;
    if (snap == NULL) {
        httpd_resp_send_err(
            req, HTTPD_500_INTERNAL_SERVER_ERROR, "Couldn't acquire unknown buffer lock, try again"
        );
        return ESP_FAIL;
    }

    cJSON *root = cJSON_CreateObject();
    if (!root) {
        unknown_buffer_unlock_after_read();
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "OOM");
        return ESP_FAIL;
    }
    cJSON_AddNumberToObject(root, "count", count);
    cJSON *arr = cJSON_CreateArray();
    if (!arr) {
        unknown_buffer_unlock_after_read();
        cJSON_Delete(root);
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "OOM");
        return ESP_FAIL;
    }

    char hex_buf[UNKNOWN_BUFFER_MAX_RAW_BYTES * FRAMING_HEX_CHARS_PER_BYTE + 1];
    for (int i = 0; i < count; i++) {
        const unknown_entry_t *e = &snap[i];
        cJSON *obj = cJSON_CreateObject();
        if (!obj) continue;

        // Decode address/command fields from the raw frame
        // Frame layout: [START=0][SRC=1-2][DST=3-4][FRAME_TYPE=5-6][CMD=7][LEN=8][HDR_CHK=9][DATA=10...]
        char addr_str[8];
        char name_buf[16];
        uint8_t src_hi = (e->raw_len > 2) ? e->raw[1] : 0;
        uint8_t src_lo = (e->raw_len > 2) ? e->raw[2] : 0;
        uint8_t dst_hi = (e->raw_len > 4) ? e->raw[3] : 0;
        uint8_t dst_lo = (e->raw_len > 4) ? e->raw[4] : 0;
        uint8_t cmd    = (e->raw_len > 7) ? e->raw[7] : 0;

        snprintf(addr_str, sizeof(addr_str), "0x%02X%02X", src_hi, src_lo);
        cJSON_AddStringToObject(obj, "src", addr_str);
        cJSON_AddStringToObject(obj, "src_name",
            get_device_name(src_hi, src_lo, name_buf, sizeof(name_buf)));

        snprintf(addr_str, sizeof(addr_str), "0x%02X%02X", dst_hi, dst_lo);
        cJSON_AddStringToObject(obj, "dst", addr_str);
        cJSON_AddStringToObject(obj, "dst_name",
            get_device_name(dst_hi, dst_lo, name_buf, sizeof(name_buf)));

        char cmd_str[7];
        snprintf(cmd_str, sizeof(cmd_str), "0x%02X", cmd);
        cJSON_AddStringToObject(obj, "cmd", cmd_str);

        // The stored bytes as hex, secret values masked: raw[] holds only the
        // first UNKNOWN_BUFFER_MAX_RAW_BYTES bytes of the frame. Every byte takes
        // the same width, so the payload (raw[10] to raw[raw_len-3]) is a slice
        // of it.
        int stored_len  = MIN((int)e->raw_len, UNKNOWN_BUFFER_MAX_RAW_BYTES);
        int hex_len     = framing_format_hex_prefix(e->raw, e->raw_len, stored_len,
                                                    hex_buf, sizeof(hex_buf));
        int payload_end = MIN((int)e->raw_len - 2, stored_len);
        if (hex_len > 0) hex_buf[hex_len - 1] = '\0';
        cJSON_AddStringToObject(obj, "raw", hex_buf);

        if (payload_end > FRAMING_PAYLOAD_OFFSET &&
            payload_end * FRAMING_HEX_CHARS_PER_BYTE <= hex_len) {
            hex_buf[payload_end * FRAMING_HEX_CHARS_PER_BYTE - 1] = '\0';
            cJSON_AddStringToObject(obj, "payload",
                                    hex_buf + FRAMING_PAYLOAD_OFFSET * FRAMING_HEX_CHARS_PER_BYTE);
        } else {
            cJSON_AddStringToObject(obj, "payload", "");
        }

        cJSON_AddBoolToObject(obj,   "is_error",   e->is_error);
        char reason_buf[24];
        cJSON_AddStringToObject(obj, "reason",     unknown_entry_reason(e, reason_buf, sizeof(reason_buf)));
        cJSON_AddNumberToObject(obj, "raw_len",    (double)e->raw_len);
        cJSON_AddNumberToObject(obj, "hits",       (double)e->hit_count);
        cJSON_AddNumberToObject(obj, "first_seen", (double)e->first_seen);
        cJSON_AddNumberToObject(obj, "last_seen",  (double)e->last_seen);

        cJSON_AddItemToArray(arr, obj);
    }

    unknown_buffer_unlock_after_read();
    cJSON_AddItemToObject(root, "entries", arr);

    char *json = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (!json) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "JSON error");
        return ESP_FAIL;
    }

    send_json(req, json);
    free(json);
    return ESP_OK;
}

static esp_err_t unknown_msgs_clear_handler(httpd_req_t *req)
{
    char buf[32];
    int remaining = req->content_len;
    while (remaining > 0) {
        int ret = httpd_req_recv(req, buf, remaining < (int)sizeof(buf) ? remaining : (int)sizeof(buf));
        if (ret <= 0) break;
        remaining -= ret;
    }

    unknown_buffer_clear();

    send_json(req, "{\"ok\":true}");
    return ESP_OK;
}

static const char UNKNOWN_MSGS_PAGE[] =
    "<div class='page-head'><h1>Unknown messages</h1>"
    "<div class='actions'>"
    "<a href='/unknown_msgs' id='dl-json' class='button outline' download><i class='i i-download' aria-hidden='true'></i>Download</a>"
    "<button id='clear-btn' class='outline' data-variant='danger'><i class='i i-trash' aria-hidden='true'></i>Clear</button>"
    "</div></div>"
    "<p class='lead'><span id='unk-count'></span>Unrecognized and error frames captured from the bus, "
    "newest first (up to " STR(UNKNOWN_BUFFER_CAPACITY) " kept). Select a row to see the full frame.</p>"
    "<div id='unk-error' role='alert' data-variant='danger' hidden></div>"
    "<p id='unk-empty' hidden class='muted'>No unknown messages recorded yet.</p>"
    "<div id='unk-table' class='table-wrap' hidden>"
    "<table><colgroup><col style='width:26%'><col style='width:8%'><col><col style='width:8%'><col style='width:22%'></colgroup>"
    "<thead><tr><th>From &rarr; to</th><th>CMD</th><th>Payload</th><th class='num'>Hits</th><th>Last seen</th></tr></thead>"
    "<tbody id='unk-tbody'></tbody></table>"
    "</div>";

static esp_err_t unknown_msgs_view_handler(httpd_req_t *req)
{
    return send_static_page(req, "Unknown messages", PAGE_UNKNOWN, UNKNOWN_MSGS_PAGE, "unknown_msgs",
                            " data-raw-max-bytes='" STR(UNKNOWN_BUFFER_MAX_RAW_BYTES) "'");
}

// ======================================================
// Debug Log Page Handler
// ======================================================
// Lines arrive over the /ws/log WebSocket (see web_log.c). The capture lives
// only in this page's memory and is downloaded as a Blob — nothing is stored
// on the device or in browser storage.

static esp_err_t log_view_handler(httpd_req_t *req)
{
    const char *page_content =
        "<div class='page-head'><h1>Debug log</h1>"
        "<div class='actions'>"
        "<button id='pause-btn' class='outline'><i id='pause-icon' class='i i-pause' aria-hidden='true'></i><span>Pause</span></button>"
        "<button id='dl-btn' class='outline'><i class='i i-download' aria-hidden='true'></i>Download</button>"
        "<button id='clear-btn' class='outline' data-variant='danger'><i class='i i-trash' aria-hidden='true'></i>Clear</button>"
        "</div></div>"
        "<p class='lead'>Live firmware log, including an <code>RX MSG</code> line for every bus frame. "
        "The capture is kept in this page only, and is lost on reload. Download it to attach to a bug report. "
        "Hex frames entered below the log are sent to the bus as-is. For <code>nc</code> or scripts, "
        "turn on the TCP bridge on the <a href='/device'>Device</a> page.</p>"
        "<div class='toolbar'>"
        "<input id='filter' type='search' placeholder='Filter, e.g. RX MSG'>"
        "<small class='muted'><span id='log-dot' class='dot' style='display:inline-block;margin-right:0.4rem'></span>"
        "<span id='log-status'>Connecting\u2026</span></small>"
        "</div>"
        // Per-level line colours (app.css .lE/.lW/...) key on the ESP-IDF
        // "X (time) TAG: ..." prefix; markers are gaps the page inserted or
        // the device reported.
        "<pre id='log' class='log'></pre>"
        "<form id='tx-form' class='toolbar mt-2'>"
        "<input id='tx-hex' type='text' class='mono' autocomplete='off' spellcheck='false' "
        "placeholder='Send hex to bus, e.g. 02 00 50 FF FF 03'>"
        "<button id='tx-btn' type='submit' class='outline' disabled>Send</button>"
        "</form>";

    return send_static_page(req, "Debug log", PAGE_LOG, page_content, "log",
                            " data-browser-max-lines='" STR(WEB_LOG_BROWSER_MAX_LINES) "'"
                            " data-display-max-lines='" STR(WEB_LOG_DISPLAY_MAX_LINES) "'"
                            " data-keepalive-ms='" STR(WEB_LOG_KEEPALIVE_MS) "'"
                            " data-rssi-weak-dbm='" STR(WIFI_RSSI_WEAK_DBM) "'"
                            " data-raw-max-bytes='" STR(UNKNOWN_BUFFER_MAX_RAW_BYTES) "'"
                            " data-tx-prefix='" WEB_LOG_TX_PREFIX "'");
}

// ======================================================
// Static File Table
// ======================================================
// To add a new static file:
//   1. Define its content as a static const char[] below
//   2. Add an entry to STATIC_FILES[]
// No other changes needed - registration is automatic.

typedef struct {
    const char *uri;
    const char *content;
    const char *content_end;    // NULL for text (strlen), non-NULL for binary (exact length)
    const char *content_type;
    const char *cache_control;  // NULL for no caching
} static_file_t;

// --- Embedded static file content (loaded from main/static/ at compile time) ---
// Symbol names are derived from the file path: slashes and dots become underscores.
// EMBED_TXTFILES adds a null terminator so the symbols can be used as C strings.

// main/static/favicon.svg  (mdi:pool, https://github.com/Templarian/MaterialDesign)
// Note: ESP-IDF derives the symbol name from the filename only, not the full path.
extern const char _binary_favicon_svg_start[];
// main/static/favicon.png  (PNG version for iOS/iPadOS, which doesn't support SVG favicons)
// Embedded as binary (EMBED_FILES) — no null terminator added.
extern const char _binary_favicon_png_start[];
extern const char _binary_favicon_png_end[];  // used to compute exact byte length
// main/static/oat.min.css  (https://oat.ink, MIT license)
extern const char _binary_oat_min_css_start[];
// main/static/app.css + app.js  (this project's theme and shared page helpers)
extern const char _binary_app_css_start[];
extern const char _binary_app_js_start[];

// Each page's own script, main/static/<name>.js, linked by send_page_script.
// A new one is added here and to EMBED_TXTFILES in main/CMakeLists.txt.
#define PAGE_SCRIPTS(X) \
    X(dashboard) X(device) X(wifi) X(status) X(mqtt) X(firmware) X(unknown_msgs) X(log) \
    X(login)
#define DECLARE_PAGE_SCRIPT(name) extern const char _binary_##name##_js_start[];
PAGE_SCRIPTS(DECLARE_PAGE_SCRIPT)

// --- File table ---

static const static_file_t STATIC_FILES[] = {
    {
        .uri           = "/static/favicon.png",
        .content       = _binary_favicon_png_start,
        .content_end   = _binary_favicon_png_end,   // binary: use exact length
        .content_type  = "image/png",
        .cache_control = "max-age=86400",
    },
    {
        .uri           = "/static/favicon.ico",
        .content       = _binary_favicon_svg_start,
        .content_end   = NULL,                      // text: use strlen
        .content_type  = "image/svg+xml",
        .cache_control = "max-age=86400",
    },
    {
        .uri           = "/static/oat.min.css",
        .content       = _binary_oat_min_css_start,
        .content_end   = NULL,
        .content_type  = "text/css",
        .cache_control = "max-age=86400",
    },
    // Pages link these with ?v=<build hash> (see send_page_start), so a
    // firmware update never leaves a browser on the previous build's copy.
    {
        .uri           = "/static/app.css",
        .content       = _binary_app_css_start,
        .content_end   = NULL,
        .content_type  = "text/css",
        .cache_control = "max-age=604800",
    },
    {
        .uri           = "/static/app.js",
        .content       = _binary_app_js_start,
        .content_end   = NULL,
        .content_type  = "application/javascript",
        .cache_control = "max-age=604800",
    },
    // Linked with ?v=<build hash> too (send_page_script). Unlike app.js they
    // hold non-ASCII text (°, ·, …), so their charset is given
#define PAGE_SCRIPT_FILE(name) {                                   \
        .uri           = "/static/" #name ".js",                   \
        .content       = _binary_##name##_js_start,                \
        .content_end   = NULL,                                     \
        .content_type  = "application/javascript; charset=utf-8",  \
        .cache_control = "max-age=604800",                         \
    },
    PAGE_SCRIPTS(PAGE_SCRIPT_FILE)
};
#define STATIC_FILES_COUNT (sizeof(STATIC_FILES) / sizeof(STATIC_FILES[0]))

// --- Generic handler (shared by all static files via /static/* wildcard) ---

static esp_err_t static_file_handler(httpd_req_t *req)
{
    // Match the path only: req->uri includes any ?v= cache-busting query
    size_t path_len = strcspn(req->uri, "?");
    for (int i = 0; i < STATIC_FILES_COUNT; i++) {
        if (strlen(STATIC_FILES[i].uri) == path_len &&
            strncmp(req->uri, STATIC_FILES[i].uri, path_len) == 0) {
            httpd_resp_set_type(req, STATIC_FILES[i].content_type);
            if (STATIC_FILES[i].cache_control) {
                httpd_resp_set_hdr(req, "Cache-Control", STATIC_FILES[i].cache_control);
            }
            ssize_t len = STATIC_FILES[i].content_end
                ? (ssize_t)(STATIC_FILES[i].content_end - STATIC_FILES[i].content)
                : HTTPD_RESP_USE_STRLEN;
            httpd_resp_send(req, STATIC_FILES[i].content, len);
            return ESP_OK;
        }
    }
    httpd_resp_send_404(req);
    return ESP_FAIL;
}

// Redirect /favicon.ico (browser convention - requested without a <link> tag)
// to the canonical location under /static/
static esp_err_t favicon_redirect_handler(httpd_req_t *req)
{
    httpd_resp_set_status(req, "301 Moved Permanently");
    httpd_resp_set_hdr(req, "Location", "/static/favicon.ico");
    httpd_resp_send(req, NULL, 0);
    return ESP_OK;
}

// ======================================================
// robots.txt Handler
// ======================================================
static esp_err_t robots_txt_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/plain");
    httpd_resp_sendstr(req, "User-agent: *\r\nDisallow: /\r\n");
    return ESP_OK;
}

// Defined with the routes below
static bool access_allowed(httpd_req_t *req, route_access_t access);

// Custom 404 error handler
// In provisioning mode: serves the WiFi config page, or the login page before
// it, for captive portal detection
// Otherwise: returns a standard 404
static esp_err_t http_404_error_handler(httpd_req_t *req, httpd_err_code_t err)
{
    if (wifi_is_provisioning_active()) {
        ESP_LOGI(TAG, "Captive portal: redirecting %s to WiFi config", req->uri);
        return access_allowed(req, ACCESS_SETUP) ? wifi_get_handler(req) : login_get_handler(req);
    }

    ESP_LOGI(TAG, "404: %s", req->uri);
    httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "404 Not found");
    return ESP_FAIL;
}

// ======================================================
// Routes
// ======================================================
// Every endpoint except the /ws/log WebSocket (web_log.c) is a row here,
// registered through route_guard. Its access level (web_auth.h) decides who
// may use it.

typedef struct {
    const char *uri;
    httpd_method_t method;
    route_access_t access;
    esp_err_t (*handler)(httpd_req_t *req);
} route_t;

static const route_t ROUTES[] = {
    { "/",                   HTTP_GET,  ACCESS_STATUS,   home_get_handler },
    { "/status",             HTTP_GET,  ACCESS_STATUS,   status_get_handler },
    { "/status_view",        HTTP_GET,  ACCESS_STATUS,   status_view_get_handler },
    { "/login",              HTTP_GET,  ACCESS_LOGIN,    login_get_handler },
    { "/login",              HTTP_POST, ACCESS_LOGIN,    login_post_handler },
    { "/logout",             HTTP_POST, ACCESS_SETTINGS, logout_post_handler },
    { "/password",           HTTP_GET,  ACCESS_PASSWORD, password_get_handler },
    { "/password",           HTTP_POST, ACCESS_PASSWORD, password_post_handler },
    { "/wifi",               HTTP_GET,  ACCESS_SETUP,    wifi_get_handler },
    { "/scan",               HTTP_GET,  ACCESS_SETUP,    scan_get_handler },
    { "/provision",          HTTP_POST, ACCESS_SETUP,    provision_post_handler },
    { "/mqtt_config",        HTTP_GET,  ACCESS_SETTINGS, mqtt_config_get_handler },
    { "/mqtt_config",        HTTP_POST, ACCESS_SETTINGS, mqtt_config_post_handler },
    { "/device",             HTTP_GET,  ACCESS_SETTINGS, device_get_handler },
    { "/usage_report",       HTTP_POST, ACCESS_SETTINGS, usage_report_post_handler },
    { "/tcp_bridge",         HTTP_POST, ACCESS_SETTINGS, tcp_bridge_post_handler },
    { "/reboot",             HTTP_POST, ACCESS_SETTINGS, reboot_post_handler },
    { "/ha-reset",           HTTP_POST, ACCESS_SETTINGS, ha_reset_post_handler },
    { "/update",             HTTP_GET,  ACCESS_SETTINGS, update_get_handler },
    { "/update",             HTTP_POST, ACCESS_SETTINGS, update_post_handler },
    { "/update/check",       HTTP_GET,  ACCESS_STATUS,   update_check_handler },    // The dashboard shows it
    { "/update/github",      HTTP_POST, ACCESS_SETTINGS, update_github_post_handler },
    { "/update/auto_check",  HTTP_POST, ACCESS_SETTINGS, update_auto_check_post_handler },
    { "/log_view",           HTTP_GET,  ACCESS_SETTINGS, log_view_handler },
    { "/unknown_msgs",       HTTP_GET,  ACCESS_SETTINGS, unknown_msgs_json_handler },
    { "/unknown_msgs_view",  HTTP_GET,  ACCESS_SETTINGS, unknown_msgs_view_handler },
    { "/unknown_msgs/clear", HTTP_POST, ACCESS_SETTINGS, unknown_msgs_clear_handler },
    { "/static/*",           HTTP_GET,  ACCESS_ASSET,    static_file_handler },
    { "/favicon.ico",        HTTP_GET,  ACCESS_ASSET,    favicon_redirect_handler },
    { "/robots.txt",         HTTP_GET,  ACCESS_ASSET,    robots_txt_handler },
};

static bool access_allowed(httpd_req_t *req, route_access_t access)
{
    return web_auth_access_allowed(access, web_auth_password_set(),
                                   web_auth_request_logged_in(req),
                                   wifi_is_provisioning_active());
}

// Answers a request that needs a login: a page being opened goes to the login
// page (which offers to set a password if there is none) and back afterwards;
// anything else, such as a page's own request or a script, gets a 401.
static esp_err_t refuse_not_logged_in(httpd_req_t *req, const route_t *route)
{
    // Browsers list text/html first when opening a page. The rest of the
    // header may not fit; the start is copied all the same.
    char accept[32] = "";
    httpd_req_get_hdr_value_str(req, "Accept", accept, sizeof(accept));
    if (route->method == HTTP_GET && strstr(accept, "text/html")) {
        char location[64];
        snprintf(location, sizeof(location), "/login?next=%s", route->uri);
        httpd_resp_set_status(req, "302 Found");
        httpd_resp_set_hdr(req, "Location", location);
        httpd_resp_set_hdr(req, "Cache-Control", "no-store");
        return httpd_resp_send(req, NULL, 0);
    }
    send_json_error(req, "401 Unauthorized",
                    web_auth_password_set() ? "Log in first" : "Set a device password first");
    return finish_refused(req);
}

// Runs the route's handler only for a request that passes the cross-site
// checks (web_origin.h) and may use the route
static esp_err_t route_guard(httpd_req_t *req)
{
    const route_t *route = (const route_t *)req->user_ctx;

    if (route->access != ACCESS_ASSET) {
        if (route->method == HTTP_POST) {
            if (!web_origin_request_allowed(req)) {
                httpd_resp_send_err(req, HTTPD_403_FORBIDDEN, "Cross-site request rejected");
                return ESP_FAIL;
            }
        } else if (!web_origin_host_allowed(req)) {
            httpd_resp_send_err(req, HTTPD_403_FORBIDDEN,
                                "Unknown host name. Open this device by its IP address or its .local name.");
            return ESP_FAIL;
        }
        if (!access_allowed(req, route->access)) {
            return refuse_not_logged_in(req, route);
        }
    }
    return route->handler(req);
}

// ======================================================
// Public Functions
// ======================================================

esp_err_t web_handlers_register(httpd_handle_t server)
{
    // httpd copies the URI and handler fields, so a stack descriptor is fine
    for (size_t i = 0; i < sizeof(ROUTES) / sizeof(ROUTES[0]); i++) {
        httpd_uri_t uri = {
            .uri      = ROUTES[i].uri,
            .method   = ROUTES[i].method,
            .handler  = route_guard,
            .user_ctx = (void *)&ROUTES[i],
        };
        httpd_register_uri_handler(server, &uri);
    }
    web_log_register(server);   // /ws/log WebSocket

    esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_SCAN_DONE, scan_done_event_handler, NULL);

    // Register custom 404 error handler for captive portal
    // This catches all unmatched URIs and redirects to the provisioning page
    httpd_register_err_handler(server, HTTPD_404_NOT_FOUND, http_404_error_handler);

    ESP_LOGI(TAG, "Web/HTTP handlers registered (with captive portal 404 redirect)");
    return ESP_OK;
}

