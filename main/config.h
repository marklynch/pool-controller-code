#ifndef CONFIG_H
#define CONFIG_H

#include <sys/param.h>  // MIN()

// ======================================================
// Network Configuration
// ======================================================

// mDNS Service Discovery
#define MDNS_HOSTNAME                  "poolcontrol"           // Hostname prefix; full hostname is poolcontrol-AABBCC.local
#define MDNS_INSTANCE_NAME             "Pool Control"          // Friendly name for HTTP service (suffix AABBCC appended at runtime)
#define MDNS_INSTANCE_DEBUG_NAME       "Pool Control Debug"    // Friendly name for TCP bridge service (suffix AABBCC appended at runtime)
#define MDNS_BRIDGE_SERVICE            "_pool-bridge"          // TCP bridge service type, advertised only while the bridge is enabled
#define MDNS_BRIDGE_PROTO              "_tcp"

// Device Identity (used in MQTT discovery)
#define DEVICE_NAME                    "Pool Controller"       // Followed by the MAC suffix
#define DEVICE_MODEL                   "ESP32-C6 Bridge"
#define DEVICE_HW_VERSION              "ESP32-C6"
#define DEVICE_MANUFACTURER            "Mark Lynch"

// HTTP Server
#define HTTP_SERVER_PORT               80
#define HTTP_MAX_URI_HANDLERS          34      // Number of endpoint handlers (31 registered; spare for growth)
#define HTTP_RECV_TIMEOUT_SEC          10      // Timeout for receiving requests
#define HTTP_SEND_TIMEOUT_SEC          10      // Timeout for sending responses
#define HTTP_STACK_SIZE                8192    // Stack size for HTTP server task
#define WEB_ORIGIN_HEADER_MAX          96      // Buffer for the Origin/Host headers checked on requests (web_origin.c)

// Web UI login (web_auth.c). Hashing runs on the HTTP server's only task, so
// the iteration count trades login time against the cost of guessing from a
// stolen hash; each hash logs how long it took
#define WEB_AUTH_PBKDF2_ITERATIONS     5000
#define WEB_AUTH_PASSWORD_MIN          8       // Device password length, in bytes
#define WEB_AUTH_PASSWORD_MAX          64
#define WEB_AUTH_SESSION_MAX_AGE_S     (30 * 24 * 3600) // How long a browser keeps its login
#define WEB_AUTH_MAX_FAILURES          5       // Wrong passwords in a row before logins are refused
#define WEB_AUTH_LOCKOUT_MIN_S         30      // First refusal; doubles with each further wrong password
#define WEB_AUTH_LOCKOUT_MAX_S         (15 * 60)
#define WEB_AUTH_README_URL            "https://github.com/marklynch/pool-controller-code#device-password"

// TCP Bridge
#define TCP_BRIDGE_PORT                7373
#define TCP_BRIDGE_DEFAULT_ON          0       // Unauthenticated log stream + bus writes: off until enabled on the Device page

// MQTT
#define MQTT_DEFAULT_PORT              1883    // Default MQTT broker port

// NTP Time Sync
#define NTP_SERVER                     "pool.ntp.org"  // NTP server for time synchronization

// DNS Server (captive portal)
#define DNS_PORT                       53      // DNS server port
#define DNS_MAX_PACKET_SIZE            512     // Maximum DNS packet size
#define DNS_TASK_STACK_SIZE            4096    // DNS server task stack size
#define DNS_TASK_PRIORITY              5       // DNS server task priority

// WiFi Provisioning
#define WIFI_PROV_SOFTAP_IP            "192.168.4.1"
#define WIFI_PROV_SOFTAP_PASSWORD      "poolsetup"     // Default password for provisioning AP
#define WIFI_PROV_SOFTAP_SSID_PREFIX   "POOL_"         // Prefix for SoftAP SSID (followed by MAC address)
// WiFi reconnection. Stored credentials are the source of truth and are never
// cleared automatically: an AP that is missing or rebooting (power outage, a
// router firmware update, the controller booting faster than the router) says
// nothing about whether they are correct. A device that has credentials retries
// forever, stepping through this backoff table and then repeating its last
// entry, so a multi-hour outage costs almost nothing and heals by itself.
#define WIFI_RETRY_BACKOFF_MS          { 1000, 2000, 5000, 15000, 30000, 60000 }

// Rescue portal. So credentials can still be changed when the network is
// genuinely gone (new router, new password, device moved), the SoftAP is
// brought up *alongside* a station that keeps retrying underneath it, and is
// taken down again the moment the station connects — it is never terminal.
// Repeated authentication failures are positive evidence of stale credentials,
// so they surface the portal sooner than an AP that is merely unreachable.
#define WIFI_RESCUE_PORTAL_DELAY_MS    (15 * 60 * 1000) // Unreachable AP: offline this long
#define WIFI_RESCUE_PORTAL_AUTH_MS     (2 * 60 * 1000)  // Rejected credentials: offline this long
#define WIFI_AUTH_FAIL_THRESHOLD       3                // Consecutive auth failures before the shorter delay applies

// WiFi supervisor task — owns rescue-portal start/stop, since the WiFi mode
// switch must not run in the event-loop task.
#define WIFI_SUPERVISOR_INTERVAL_MS    1000
#define WIFI_SUPERVISOR_STACK          4096
#define WIFI_SUPERVISOR_PRIORITY       4

// How long startup waits for an address before carrying on. Bounded so the bus
// bridge and local services come up whether or not the network does.
#define WIFI_STARTUP_WAIT_MS           15000

// WiFi Scanning
#define WIFI_SCAN_TIME_MIN_MS          100     // Minimum scan time per channel
#define WIFI_SCAN_TIME_MAX_MS          300     // Maximum scan time per channel
#define WIFI_SCAN_MAX_RESULTS          20      // Maximum number of scan results to return
#define WIFI_SCAN_POLL_MS              1000    // Web UI interval between /scan polls while a scan runs
#define WEB_DASHBOARD_REFRESH_MS       15000   // Web UI dashboard re-fetches /status this often while the tab is visible
#define WEB_DASHBOARD_STALE_S          60      // Dashboard flags the bus data as stale once nothing has been decoded for this long (the Touchscreen's clock alone arrives every minute)
#define WEB_CLOCK_DRIFT_WARN_MIN       5       // Dashboard warns when the Touchscreen's clock is this many minutes or more away from network time
#define WIFI_SCAN_MAX_AGE_MS           30000   // A scan started longer ago than this is stale (or stuck) and is redone
#define WIFI_RSSI_WEAK_DBM             -75     // Web UI flags WiFi RSSI below this as weak (dashboard, WiFi and Device pages, Debug log download): dropouts become likely

// ======================================================
// Pool Hardware Limits
// ======================================================

#define TEMP_SETPOINT_MIN_C            10      // Minimum allowable setpoint temperature (°C)
#define TEMP_SETPOINT_MAX_C            42      // Maximum allowable setpoint temperature (°C)

// Chlorinator setpoints accepted from Home Assistant (sent as CMD 0x1E).
// Deliberately narrower than the Touchscreen (pH 4.0-10.0, ORP 200-900 mV),
// so a mistyped or automated value can't set an extreme target remotely; the
// full range stays available at the Touchscreen. See PROTOCOL.md CMD 0x1E.
#define CHLOR_PH_SETPOINT_MIN          7.0     // Minimum allowable pH setpoint
#define CHLOR_PH_SETPOINT_MAX          8.0     // Maximum allowable pH setpoint
#define CHLOR_ORP_SETPOINT_MIN_MV      300     // Minimum allowable ORP setpoint (mV)
#define CHLOR_ORP_SETPOINT_MAX_MV      800     // Maximum allowable ORP setpoint (mV)
#define CHLOR_ORP_SETPOINT_STEP_MV     5       // ORP step the Touchscreen uses (mV); HA values are rounded to it

#define MAX_CHANNELS                   8       // Maximum number of controllable channels
#define MAX_HEATERS                    2       // Maximum number of heaters
#define MAX_LIGHT_ZONES                8       // Maximum number of light zones (protocol max)
#define MAX_VALVE_SLOTS                2       // Maximum number of valve slots
#define MAX_FAVOURITES                 8       // Pool + Spa (built-ins) + Favourites 1–6 (user)
#define MAX_TIMERS                     16      // Maximum number of timers (registers 0x08-0x17)
#define MAX_REGISTER_LABELS            32      // Maximum number of register label entries
#define MAX_SEEN_DEVICES               16      // Maximum number of distinct source addresses tracked

// ======================================================
// UART/Bus Configuration
// ======================================================

// Hardware Configuration
#define BUS_UART_NUM                   UART_NUM_1  // UART port number
#define BUS_BAUD_RATE                  9600        // Baud rate (change to match your bus protocol)
#define BUS_TX_GPIO                    2           // TX GPIO (GPIO2 -> NPN base via 10k resistor)
#define BUS_RX_GPIO                    1           // RX GPIO (GPIO1 <- voltage divider tap)

// UART Buffers
#define UART_RX_BUFFER_SIZE            2048
#define UART_TX_BUFFER_SIZE            2048
#define UART_RX_TIMEOUT_MS             15     // Timeout waiting for RX read (at 9600 baud, ~1ms per byte)
#define UART_TX_TIMEOUT_MS             100     // Timeout waiting for TX completion

// Bus TX collision avoidance (listen-before-talk) and detection (echo check).
// At 9600 baud one byte takes ~1.04 ms on the wire.
#define BUS_TX_IDLE_MS                 5       // Bus must be silent this long after a frame end (0x03) before we transmit (~5 byte times)
#define BUS_TX_IDLE_NO_END_MS          50      // Silence needed instead when the last byte wasn't 0x03: a device pausing mid-frame, or a frame cut short
#define BUS_TX_IDLE_JITTER_MS          5       // Plus a random 0..N ms so two waiting senders don't start together
#define BUS_TX_QUIET_TIMEOUT_MS        1000    // Give up waiting for a quiet bus after this and transmit anyway
#define BUS_TX_ECHO_TIMEOUT_MS         50      // How long after TX completes to wait for our own echo
#define BUS_TX_MAX_ATTEMPTS            4       // Transmit attempts before giving up on a colliding frame
#define BUS_TX_BACKOFF_BASE_MS         20      // Backoff before retry n is a random BASE*2^(n-1) .. 2x that

// ======================================================
// LED Configuration
// ======================================================

#define LED_GPIO                       8       // WS2812 RGB LED GPIO pin
#define LED_FLASH_DURATION_MS          50      // Flash duration in milliseconds

// ======================================================
// TCP Bridge Configuration
// ======================================================

#define TCP_UART_BUFFER_SIZE           64     // UART read buffer for TCP bridge - large enough for typical bus messages
#define TCP_BUFFER_SIZE                256     // TCP socket buffer size
#define TCP_LINE_BUFFER_SIZE           512     // Line buffering for TCP bridge
// Bus reader/decoder task stack. Decoding a frame can publish to MQTT, including
// a Home Assistant discovery config and its log line, all on this stack: a
// chlorinator setpoint peaks at about 5.6 KB (-fstack-usage on the C6). The
// handlers publish straight from the live state rather than a pool_state_t
// copy (~2.5 KB each), so keep it that way or re-measure.
#define TCP_TASK_STACK_SIZE            8192    // TCP bridge task stack size
#define TCP_TASK_PRIORITY              5       // TCP bridge task priority

// ======================================================
// Web Log Viewer (/log_view page, /ws/log WebSocket)
// ======================================================

#define WEB_LOG_RING_SIZE              8192    // Bytes of log queued for viewers between sends (static, always allocated)
#define WEB_LOG_FRAME_MAX              1024    // Max bytes per WebSocket text frame (static send buffer)
#define WEB_LOG_TX_PREFIX              "TX "   // Page -> device frame: "TX <hex>" sends <hex> to the bus
#define WEB_LOG_RX_MAX                 (3 + 3 * BUS_MESSAGE_MAX_SIZE)  // Largest frame accepted from the page: prefix + a full frame as spaced hex
#define WEB_LOG_TX_QUEUE_LEN           2       // Bus sends queued from the page while one is in progress
#define WEB_LOG_MAX_CLIENTS            2       // Concurrent viewers; a new one evicts the oldest
#define WEB_LOG_FLUSH_MS               100     // Sender batches lines for this long between frames
#define WEB_LOG_STALL_MS               5000    // Disconnect a viewer whose socket has had no room for a frame for this long
#define WEB_LOG_TASK_STACK             4096    // Sender task stack: bus_send_message's parse + hex-log buffers, plus the logging path
#define WEB_LOG_TASK_PRIORITY          3       // Below the TCP bridge so logging never starves bus reads
#define WEB_LOG_KEEPALIVE_MS           20000   // Page sends a keepalive this often to stay off httpd's LRU purge
#define WEB_LOG_BROWSER_MAX_LINES      50000   // Page keeps at most this many lines, dropping the oldest
#define WEB_LOG_DISPLAY_MAX_LINES      2000    // Page renders at most this many of the matching lines

// TCP keepalive — reap a silently dead client (one that never sends FIN/RST)
// so the single client slot is freed. Worst-case detection time is roughly
// IDLE + INTERVAL * COUNT seconds.
#define TCP_KEEPALIVE_IDLE_SEC         30      // Idle seconds before the first keepalive probe
#define TCP_KEEPALIVE_INTERVAL_SEC     5       // Seconds between probes
#define TCP_KEEPALIVE_COUNT            3       // Failed probes before dropping the connection

// ======================================================
// Background Tasks
// ======================================================

// Stack sizes and priorities of the tasks that have no section of their own
// above. A stack must hold the logging path too (vprintf plus the TCP
// log-forward hook's 256-byte buffer) wherever the task logs.
#define CHANNEL_ENERGY_TASK_STACK        4096  // Reads only the per-channel and pump watts under the lock, then prints and publishes a number
#define CHANNEL_ENERGY_TASK_PRIORITY     1     // Lowest: it integrates over the time that actually elapsed, so being delayed costs nothing
#define DIAGNOSTICS_TASK_STACK           4096  // The logging path plus cJSON and an MQTT publish (heap log + HA diagnostic sensors)
#define DIAGNOSTICS_TASK_PRIORITY        1     // Never time-critical
#define REGISTER_REQUESTER_TASK_STACK    4096
#define REGISTER_REQUESTER_TASK_PRIORITY 2
#define VERSION_BROADCAST_TASK_STACK     3072  // bus_send_bytes' hex log buffer plus the logging path
#define VERSION_BROADCAST_TASK_PRIORITY  2
#define LED_FLASH_TASK_STACK             2048
#define LED_FLASH_TASK_PRIORITY          2
#define HA_RESET_TASK_STACK              4096
#define HA_RESET_TASK_PRIORITY           5

// ======================================================
// Buffer Sizes
// ======================================================

// Message Buffers
#define BUS_MESSAGE_MAX_SIZE           256     // Maximum bus message size in bytes

// HTTP Response Buffers
#define HTTP_PROVISION_BUFFER_SIZE     1024    // Buffer for provisioning requests (SSID 32 + WiFi and device passwords 64 each, with room for JSON escapes)
#define HTTP_LOGIN_BUFFER_SIZE         1024    // Buffer for login and password-change requests (two passwords, with room for JSON escapes)
#define HTTP_DISCARD_BODY_MAX          2048    // Read and discard a refused request's body up to this size; close the connection on a larger one
#define HTTP_MQTT_CONFIG_BUFFER_SIZE   512     // Buffer for MQTT config requests
#define HTTP_OTA_BUFFER_SIZE           4096    // Buffer for OTA firmware chunks

// ======================================================
// Timeouts & Delays
// ======================================================

// General Timeouts
#define MUTEX_TIMEOUT_MS               100     // Timeout for acquiring mutexes
#define TASK_DELAY_MS                  1000    // Standard task delay

// OTA Update
#define OTA_REBOOT_DELAY_MS            2000    // Delay before reboot after OTA
#define OTA_UPLOAD_TIMEOUT_MS          120000  // 2 minutes max for OTA upload
#define OTA_MAX_FIRMWARE_SIZE          0x1E0000 // Must match ota_0/ota_1 partition size in partitions.csv
#define OTA_CONFIRM_DELAY_MS           60000   // A new image must run this long without a reset before it is
                                                // confirmed; a reset sooner rolls back to the previous image
#define BOOTLOADER_ROLLBACK_MIN_VERSION 2      // First CONFIG_BOOTLOADER_PROJECT_VER built with rollback support

// ======================================================
// GitHub Firmware Update
// ======================================================

// Repository that publishes firmware releases. The latest release is resolved
// via https://github.com/<owner>/<repo>/releases/latest and the OTA image is
// pulled from that release's asset (named <asset_prefix><tag>.bin, matching the
// artifact the build workflow uploads).
#define FW_UPDATE_GITHUB_OWNER         "marklynch"
#define FW_UPDATE_GITHUB_REPO          "pool-controller-code"
#define FW_UPDATE_ASSET_PREFIX         "pool-controller-update-"  // + <tag> + ".bin"

#define FW_UPDATE_CHECK_INTERVAL_S     (12 * 60 * 60)  // Re-check GitHub every 12 hours. In seconds:
                                                // as ms, pdMS_TO_TICKS overflows its 32-bit maths
#define FW_UPDATE_WIFI_POLL_MS         10000    // While a scheduled run waits for WiFi, re-check this often
#define FW_UPDATE_AUTO_CHECK_DEFAULT_ON 1       // Periodic checks run until the user turns them off
#define FW_UPDATE_STARTUP_DELAY_MS     30000    // Wait after boot before the first check
#define FW_UPDATE_HTTP_TIMEOUT_MS      15000    // Per-request timeout for the version check
#define FW_UPDATE_OTA_TIMEOUT_MS       60000    // Socket timeout while downloading the image
#define FW_UPDATE_HTTP_BUF_SIZE        2048     // GitHub redirects the asset download to a
                                                // signed URL well over the 512-byte default;
                                                // needed for both the Location header (RX)
                                                // and the redirected request line (TX)
#define FW_UPDATE_TASK_STACK           8192     // Stack for the check/install task (TLS is heavy)
#define FW_UPDATE_CHECK_TASK_PRIORITY  3
#define FW_UPDATE_INSTALL_TASK_PRIORITY 4

// Number of most-recent releases to track (latest + 4 prior), so the web UI
// can offer installing/rolling back to a specific version.
#define FW_UPDATE_MAX_VERSIONS         5
#define FW_UPDATE_VERSION_LEN          48       // Max length of a version tag string

// ======================================================
// Anonymous Usage Reporting
// ======================================================

// Sent from the firmware-update check task on its fixed schedule only
// (FW_UPDATE_STARTUP_DELAY_MS after boot, then every
// FW_UPDATE_CHECK_INTERVAL_S), never on a requested check. The host is a domain we control
// rather than *.workers.dev, so the backend can move without stranding
// devices already in the field.
#define USAGE_REPORT_URL               "https://api.poolcontrol.io/v1/usage"
#define USAGE_REPORT_TIMEOUT_MS        5000     // Per-request timeout; a slow endpoint must not hold up the check task
#define USAGE_REPORT_DEFAULT_ON        1        // Opt-out: enabled until the user turns it off
#define USAGE_REPORT_README_URL        "https://github.com/" FW_UPDATE_GITHUB_OWNER "/" FW_UPDATE_GITHUB_REPO "#usage-reporting"

#endif // CONFIG_H
