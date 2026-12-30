#ifndef WEB_ROUTES_H
#define WEB_ROUTES_H

/**
 * Every web UI endpoint except the /ws/log WebSocket (web_log.c), as
 * X(uri, method, access, handler). web_handlers.c builds its ROUTES table
 * from this. It is a list of its own so that the host test can check each
 * route's access level (web_auth.h) without the handlers: a route that isn't
 * ACCESS_SETTINGS must be listed in test/test_web_auth.c too.
 */
#define WEB_ROUTES(X) \
    X("/",                   HTTP_GET,  ACCESS_STATUS,   home_get_handler)                                      \
    X("/status",             HTTP_GET,  ACCESS_STATUS,   status_get_handler)                                    \
    X("/status_view",        HTTP_GET,  ACCESS_STATUS,   status_view_get_handler)                               \
    X("/login",              HTTP_GET,  ACCESS_LOGIN,    login_get_handler)                                     \
    X("/login",              HTTP_POST, ACCESS_LOGIN,    login_post_handler)                                    \
    X("/logout",             HTTP_POST, ACCESS_SETTINGS, logout_post_handler)                                   \
    X("/password",           HTTP_GET,  ACCESS_PASSWORD, password_get_handler)                                  \
    X("/password",           HTTP_POST, ACCESS_PASSWORD, password_post_handler)                                 \
    X("/wifi",               HTTP_GET,  ACCESS_SETUP,    wifi_get_handler)                                      \
    X("/scan",               HTTP_GET,  ACCESS_SETUP,    scan_get_handler)                                      \
    X("/provision",          HTTP_POST, ACCESS_SETUP,    provision_post_handler)                                \
    X("/mqtt_config",        HTTP_GET,  ACCESS_SETTINGS, mqtt_config_get_handler)                               \
    X("/mqtt_config",        HTTP_POST, ACCESS_SETTINGS, mqtt_config_post_handler)                              \
    X("/device",             HTTP_GET,  ACCESS_SETTINGS, device_get_handler)                                    \
    X("/usage_report",       HTTP_POST, ACCESS_SETTINGS, usage_report_post_handler)                             \
    X("/tcp_bridge",         HTTP_POST, ACCESS_SETTINGS, tcp_bridge_post_handler)                               \
    X("/reboot",             HTTP_POST, ACCESS_SETTINGS, reboot_post_handler)                                   \
    X("/ha-reset",           HTTP_POST, ACCESS_SETTINGS, ha_reset_post_handler)                                 \
    X("/update",             HTTP_GET,  ACCESS_SETTINGS, update_get_handler)                                    \
    X("/update",             HTTP_POST, ACCESS_SETTINGS, update_post_handler)                                   \
    X("/update/check",       HTTP_GET,  ACCESS_STATUS,   update_check_handler)    /* The dashboard shows it */  \
    X("/update/github",      HTTP_POST, ACCESS_SETTINGS, update_github_post_handler)                            \
    X("/update/auto_check",  HTTP_POST, ACCESS_SETTINGS, update_auto_check_post_handler)                        \
    X("/log_view",           HTTP_GET,  ACCESS_SETTINGS, log_view_handler)                                      \
    X("/unknown_msgs",       HTTP_GET,  ACCESS_SETTINGS, unknown_msgs_json_handler)                             \
    X("/unknown_msgs_view",  HTTP_GET,  ACCESS_SETTINGS, unknown_msgs_view_handler)                             \
    X("/unknown_msgs/clear", HTTP_POST, ACCESS_SETTINGS, unknown_msgs_clear_handler)                            \
    X("/static/*",           HTTP_GET,  ACCESS_ASSET,    static_file_handler)                                   \
    X("/favicon.ico",        HTTP_GET,  ACCESS_ASSET,    favicon_redirect_handler)                              \
    X("/robots.txt",         HTTP_GET,  ACCESS_ASSET,    robots_txt_handler)

#endif // WEB_ROUTES_H
