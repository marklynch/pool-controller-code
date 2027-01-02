# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Project Overview

ESP32-C6 firmware that bridges an Connect 10 pool controller's serial bus to TCP/WiFi. The device listens to the control bus, decodes proprietary protocol messages, and exposes a TCP server for monitoring and control.

## Build Commands

```bash
idf.py build          # Build the project
idf.py flash          # Flash to device
idf.py flash monitor  # Build, flash, and monitor serial output
idf.py fullclean      # Clean build
```

Requires ESP-IDF v5.5.5+ (the Debug Log WebSocket needs its handshake callbacks) with environment sourced (`. $IDF_PATH/export.sh`).

## Architecture

**Modular firmware** with the following structure:

### Core Modules (`main/` directory)

- **main.c**: Application entry point and startup sequencing. Startup does not block on the network — it waits a bounded `WIFI_STARTUP_WAIT_MS` for an address, then brings up the bus bridge and local services regardless
- **wifi_provisioning.c/.h**: WiFi station lifecycle, reconnect backoff, mDNS, HTTP server startup, and the rescue portal. A supervisor task owns portal start/stop, since switching WiFi mode from the event-loop task can wedge it
- **bus.c/.h**: UART bus interface — init, read, and hex-string send (`bus_init`, `bus_read`, `bus_send_message`). Sends wait for a quiet bus (listen-before-talk: a short silence after a frame's `0x03` end byte, a longer one otherwise, so a device pausing mid-frame isn't talked over), then verify their own echo and back off/retry on a collision
- **tcp_bridge.c/.h**: Bus reader/decoder task plus the TCP server (port 7373) that bridges it to/from a network client. The server is off by default (NVS `tcp_bridge/enabled`, switched on the Device page); turning it off closes only the listener and client, never the bus reading. The `_pool-bridge._tcp` mDNS advert follows the setting (`wifi_mdns_set_bridge_advertised`)
- **message_decoder.c/.h**: Protocol decoder: dispatches each frame on its command byte to a handler that validates the payload, updates pool state and publishes
- **pool_state.c/.h**: Global pool state structure and definitions
- **channel_states.c**: Channel state name table (CMD 0x0B code space), shared by the decoder, the web UI and the MQTT pump-mode select
- **device_address.h**: Bus device addresses as 16-bit names (`ADDR_TOUCHSCREEN`, `ADDR_BROADCAST`, `ADDR_SELF`, ...), used for routing by source, as send destinations and by `get_device_name()`; use a name rather than a bare address
- **filter_pump_type.c/.h**: Learns whether the Filter channel drives a single- or multi-speed pump, from the states CMD 0x0B reports for it, and persists the answer in NVS. Decides the pump-mode select's MQTT option list
- **pump_telemetry.c/.h**: Persists `pool_state.pump_telemetry_seen` (a CMD 0x3B pump broadcast has ever been decoded) in NVS: loaded into the state at boot, saved on the first broadcast ever, so the Filter-off zeroing works before the first broadcast of the new boot. Does the same for `pool_state.pump_reports_power` (the broadcast carries power as well as speed), saved when it changes, so a speed-only pump gets no power reading
- **register_requester.c/.h**: Proactively sends CMD 0x39 register read requests when Internet Gateway is absent, and re-reads timers and favourites every 20 min (the Touchscreen never announces edits to them); woken immediately when a new light zone is configured. Also serves one-off read-backs queued after a register write (`register_requester_read_back`), regardless of gateway presence
- **version_broadcast.c/.h**: Broadcasts this firmware's own CMD 0x0A Firmware Version from `0xAC1D` (release major.minor) at startup and every 60 s, so the Touchscreen lists the bridge among its devices
- **mqtt_poolclient.c/.h**: MQTT client lifecycle and connection management
- **mqtt_publish.c/.h**: MQTT publishing functions for pool state updates
- **mqtt_discovery.c/.h**: Home Assistant MQTT discovery integration. Every entity is built the same way: `entity_begin(name)`, the entity's own fields, then `entity_finish(root, component, uid, slug_fmt, ...)`, which adds the identity fields, availability topic and device block, and publishes. `entity_uid()` formats the unique_id (`pool_controller_<mac>_<role>`)
- **mqtt_commands.c/.h**: MQTT command subscription and handling. One table, `COMMANDS`, lists every command topic (`"channel/%d/set"`, with the range of its `%d`) and its handler; it drives both the subscriptions taken on each connect and the dispatch of incoming messages, so a new command is one row. Includes the device-management commands (update, reboot, entity reset)
- **mqtt_topic.c/.h**: Formats this device's topics, `pool/<device id>/<suffix>` (`mqtt_topic`), and strips that prefix from an incoming topic (`mqtt_topic_suffix`). Host-tested
- **firmware_update.c/.h**: GitHub release checker + pull-based OTA. Periodically reads the repo's recent release tags from the streamed `releases.atom` feed (latest + prior versions), compares the newest against the running build, and can install any tracked release's update binary over HTTPS (`esp_https_ota`). Exposes status + the version list to the web UI and the Home Assistant `update` entity. All checks run in its check task; the web and HA buttons only wake it (`firmware_update_request_check`). The periodic check can be turned off (NVS `fw_update/auto_check`), but the task keeps its schedule for the usage ping
- **firmware_version.c/.h**: Version tag parsing and ordering (`v1.22.1 < v2.0.0-rc1 < v2.0.0`, `git describe` suffixes ignored) and the choice of release to offer: the newest stable one, or for an installed release candidate the newest release not older than it. Pure C, host-tested
- **usage_report.c/.h**: Anonymous usage ping (`POST {"id","v"}` to `USAGE_REPORT_URL`), sent from the `firmware_update` check task on its fixed schedule only (shortly after boot, then every 12 h, whether or not automatic release checks are on) — never on a requested "check now". The install ID is 8 random bytes in NVS (`usage/id`), never derived from the MAC or serial. On by default; the enabled flag (`usage/enabled`) is set from the update page. Opting out sets `usage/del_pending`, and the check task (woken via `firmware_update_wake`) sends `DELETE USAGE_REPORT_URL/<id>` until the server confirms; the ID is kept. Pings are fire-and-forget: no retries, failures logged at debug level. The Cloudflare Worker + D1 backend (serving `api.poolcontrol.io`) lives in `api/`
- **system_clock.h**: `clock_is_set()`, whether a `time()` reading is a real wall-clock time (NTP has set the clock since boot); use it rather than comparing against an epoch yourself
- **nvs_settings.c/.h**: Single-u8 NVS settings helpers (`nvs_settings_get_u8`, `nvs_settings_set_u8`), for modules that persist a flag in their own namespace
- **web_handlers.c/.h**: HTTP server endpoints (status, provisioning, MQTT config) and the web UI pages. Every page goes through `send_page_start`/`send_page_end` (shell plus the grouped sidebar from `NAV_ITEMS`); chunks go out via `send_str`, which skips empty strings since a zero-length chunk ends the response, and JSON replies via `send_json`. Styling builds on Oat (`static/oat.min.css`) with the project theme, light/dark tokens and icon masks in `static/app.css`; helpers shared by pages live in `static/app.js` (`$` for `getElementById`, `mkEl` to build an element, `fetchJson` for every JSON request (it rejects on an HTTP error status, and with an optional timeout), alerts, restart confirmation and countdown (`confirmRestart`, `restartReload`, used by every action that restarts the device), settings switches, date and download-name formatting, message and resync summaries); put anything a second page needs there rather than in a page's own script. Each page's own script is a file of its own, `static/<page>.js`, wrapped whole in an IIFE so it adds no globals (so the page's HTML binds no handlers inline), with `function` for event listeners and arrows for other callbacks, listed in `PAGE_SCRIPTS` and `main/CMakeLists.txt` and linked by `send_page_script`, which passes it any `config.h` values as `data-` attributes (read from `document.currentScript.dataset`). All of them are linked with `?v=<ELF hash>` so a new build is never served a cached older copy
- **web_log.c/.h**: Live log feed for the web UI's Debug Log page (`/log_view`). The log vprintf hook (in `tcp_bridge.c`) copies each formatted line into a fixed ring buffer, without blocking, while a viewer is connected. A sender task batches the lines to the `/ws/log` WebSocket clients via `httpd_queue_work`, and also transmits `TX <hex>` frames the page sends (queued from the WS handler so a slow bus send never stalls httpd). A batch is sent only once every viewer's socket has room, since a blocked send would stall httpd; a viewer stuck for `WEB_LOG_STALL_MS` is disconnected. Connections from a foreign `Origin` are rejected. The capture itself lives only in the browser
- **web_origin.c/.h**: Cross-site checks. For every POST and the `/ws/log` handshake: a request with an `Origin` must be same-origin, and its `Host` must be an IP address or this device's `<mdns-hostname>.local` (any host while the rescue portal is up); requests without `Origin` (scripts, tools) pass. For GETs, which carry no `Origin`: the same `Host` rule alone, against DNS rebinding. Every endpoint but `/ws/log` is a row of `WEB_ROUTES` in `web_routes.h`, registered behind `route_guard`, so add new endpoints there, with their access level (`web_auth.h`; `ACCESS_ASSET` skips the checks). `test_web_auth.c` fails for any route below `ACCESS_SETTINGS` that isn't in its list of exceptions. Host-tested
- **web_auth.c/.h**: The web UI's device password and login. NVS (`web_auth`) holds a salted PBKDF2 hash and one random session token, sent as a cookie and shared by every logged-in browser; replacing it signs them all out. Wrong passwords are counted and then refused for a time, never by sleeping, since all of it runs on the HTTP server's only task. `web_auth_access_allowed()` holds the rule for each `route_access_t` in `WEB_ROUTES`; `route_guard` applies it, and the `/ws/log` handshake checks the login itself. Never log the password, hash, token or cookie. Host-tested, with a stand-in PBKDF2 (`test/pbkdf2_stub.c`)
- **led_helper.c/.h**: WS2812 LED control for status indication
- **device_diagnostics.c/.h**: Low-priority task that logs heap stats (free, min-free watermark, largest block) every 5 minutes for leak/fragmentation diagnostics, and publishes the Home Assistant diagnostic sensors (WiFi signal, free and min-free heap, last boot time). Woken early by `device_diagnostics_wake()` on each MQTT connect and NTP sync; the last boot time is published once per MQTT connection, once NTP has set the clock

### Key Components

- **WiFi Station**: Connects to configured network and reconnects indefinitely with capped exponential backoff. Stored credentials are never cleared automatically — an unreachable AP is not evidence they are wrong
- **WiFi Provisioning**: Rescue portal (SoftAP) with web-based credential configuration at http://192.168.4.1. Runs in APSTA alongside a still-retrying station and is torn down once that connects, so it is never a terminal state. Raised when no credentials are stored, or after the grace period in `config.h` (shorter when the AP actively rejects the credentials)
- **Bus Interface**: 9600 baud on GPIO1 (RX) / GPIO2 (TX), TX inverted for transistor-based bus interface; encapsulated in `bus.c`
- **TCP Bridge**: Port 7373, off by default (enable on the Device page), mirrors the log output to clients (each bus frame appears in the decoder's `RX MSG` line), accepts hex string commands from clients
- **Protocol Decoder**: Dispatches on the command byte (`data[7]`) through `CMD_TABLE`; handlers validate their own payload
- **MQTT Integration**: Publishes pool state to Home Assistant, supports discovery and commands
- **HTTP API**: Web interface for status viewing and configuration
- **RGB LED**: WS2812 status indication (purple=unconfigured, yellow=connected, flashing for RX/TX)

## Configuration

Hardware pin configuration in `main/config.h`:
- `BUS_TX_GPIO`, `BUS_RX_GPIO` - UART pins (GPIO2, GPIO1)
- `TCP_PORT` - Server port (default 7373)

LED configuration in `led_helper.c`:
- `LED_GPIO` - WS2812 LED pin (GPIO8)

## Protocol Decoding

The full protocol description is in the `PROTOCOL.md` file.

`dispatch_message()` in `message_decoder.c` looks up every frame's command byte (`data[7]`) in `CMD_TABLE`, a 256-entry array indexed by command byte that holds each command's name and handler. It does not check the source, destination, LEN or frame type: the handler validates the payload. A row with a NULL handler names a documented command that isn't decoded yet, so the unhandled-message log labels it. Register data (CMD 0x38) is routed on to a handler by `(reg_id, slot)` through the `REGISTER_HANDLERS` table. Both tables sit below the handlers, so handlers need no forward declarations.

To add a new message decoder:
1. Write a handler `static bool handle_xxx(data, len, payload, payload_len, addr_info, ctx)` in `message_decoder.c`, above the dispatch tables
2. Add its row to `CMD_TABLE`: `[0xNN] = {"Name", handle_xxx},` (replacing a NULL-handler row if the command already has one). A duplicate row is a build error (`-Werror=override-init`)
3. In the handler, check `payload_len` before reading the payload, and pass any value outside the documented range to `record_undocumented()` (outside the state lock)
4. Extract the fields and update `pool_state_t` under the state mutex (`state_lock`/`state_unlock`)
5. Optionally publish state changes via `mqtt_publish_*()`
6. Return `true` if decoded, `false` if the frame can't be decoded (it is then counted and recorded as unhandled)
7. Add a sample to `test/samples/` so the replay test covers it; the replay test compares the decoder's log lines exactly, so changing a log line, or a `CMD_TABLE` name that appears in an unhandled-message line, means updating the samples that contain it

When the payload layout and meaning depend on the sender, point the row at a small router that picks a handler by source address, as `handle_device_status()` (CMD 0x12) and `handle_temp_settings()` (CMD 0x17) do; `handle_temp_set_cmd()` (0x19), `handle_chlor_setpoint()` (0x1D) and `handle_chlor_reading()` (0x1F) route by slot byte the same way. When only the layout differs and the meaning is the same, choose by `payload_len` in the handler, as `handle_temp_reading()` (CMD 0x16) and `handle_pump_speed()` (CMD 0x3B) do.

## Module Dependencies

```
main.c
  ├─> bus (UART init, read, send)
  ├─> tcp_bridge (bus <-> TCP forwarding)
  │     ├─> web_log (feed log lines to the web Debug Log page)
  │     └─> message_decoder (decode bus messages)
  │           ├─> mqtt_publish (publish state changes)
  │           ├─> filter_pump_type (learn the filter pump type from CMD 0x0B)
  │           ├─> pump_telemetry (remember a telemetry pump exists)
  │           └─> register_requester (notify on new light zone)
  ├─> register_requester (auto-poll missing registers when GW absent)
  │     └─> bus (send CMD 0x39 requests)
  ├─> version_broadcast (announce our CMD 0x0A firmware version)
  │     ├─> firmware_version (parse the running version)
  │     └─> bus (send CMD 0x0A)
  ├─> mqtt_poolclient (MQTT connection)
  │     ├─> device_diagnostics (wake it to publish on connect)
  │     ├─> mqtt_discovery (Home Assistant integration)
  │     ├─> mqtt_commands (subscribe to and handle MQTT commands)
  │     │     ├─> mqtt_topic (format and match command topics)
  │     │     ├─> firmware_update, mqtt_discovery (device-management commands)
  │     │     └─> register_requester (read a register back after writing it)
  │     └─> firmware_update (publish update state on connect)
  ├─> usage_report (load/create the anonymous install ID)
  ├─> firmware_update (GitHub release check + pull OTA)
  │     ├─> firmware_version (order tags, pick the release to offer)
  │     ├─> mqtt_poolclient (publish HA update entity state)
  │     └─> usage_report (anonymous ping after each release check)
  ├─> web_handlers (HTTP API)
  │     ├─> firmware_update (check/install from GitHub)
  │     ├─> firmware_version (flag pre-release tags in the version list)
  │     ├─> usage_report (enable/disable from the update page)
  │     ├─> tcp_bridge (enable/disable the TCP server from the Device page)
  │     ├─> web_origin (cross-site checks on every route)
  │     ├─> web_auth (device password and login)
  │     └─> web_log (/ws/log WebSocket endpoint)
  │           ├─> web_origin (cross-site check on the handshake)
  │           ├─> web_auth (login check on the handshake)
  │           └─> bus (send hex frames typed into the Debug Log page)
  ├─> led_helper (status LED)
  └─> device_diagnostics (heap-stats logging, HA diagnostic sensors)
        └─> mqtt_publish (publish the diagnostic states)
```
