#include "mqtt_commands.h"
#include "config.h"
#include "message_decoder.h"
#include "mqtt_poolclient.h"
#include "mqtt_publish.h"
#include "pool_state.h"
#include "bus.h"
#include "register_requester.h"
#include "channel_power.h"
#include "mqtt_topic.h"
#include "mqtt_discovery.h"
#include "firmware_update.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include <string.h>
#include <stdlib.h>
#include <inttypes.h>

static const char *TAG = "MQTT_COMMANDS";

// ======================================================
// UART Command Helpers
// ======================================================

// Send a command frame to the pool bus, filling in its header checksum
// (byte 9, the sum of bytes 0-8) so callers can leave it 0x00
static void send_uart_command(uint8_t *data, size_t len)
{
    uint8_t hdr_ck = 0;
    for (int i = 0; i < 9; i++) hdr_ck += data[i];
    data[9] = hdr_ck;

    if (bus_send_bytes(data, len) < 0) {
        ESP_LOGE(TAG, "Failed to send UART command");
    }
}

// ======================================================
// Channel Control
// ======================================================

static void handle_channel_command(int channel_id, const char *payload, int payload_len)
{
    ESP_LOGI(TAG, "Channel %d command: %.*s", channel_id, payload_len, payload);

    uint8_t channel_idx = channel_id - 1;

    // Build toggle command
    // Pattern: 02 AC 1D FF FF 80 00 10 0D 66 [CHANNEL_IDX] [CHECKSUM] 03
    // Checksum = channel_idx (only data byte)
    uint8_t cmd[] = {
        0x02,       // START
        SELF_DEVICE_ID_HI, SELF_DEVICE_ID_LO,   // SOURCE: this firmware (Pool Controller ESP32)
        0xFF, 0xFF, // DEST: Broadcast
        0x80, 0x00, // CONTROL
        0x10, 0x0D, // CMD, LEN
        0x00,       // HDR checksum, filled in by send_uart_command
        channel_idx,       // Channel index (0-based)
        channel_idx,       // Checksum (= channel index)
        0x03               // END
    };

    ESP_LOGI(TAG, "Toggling channel %d", channel_id);
    send_uart_command(cmd, sizeof(cmd));
}

// Set a channel directly to a named state via CMD 0x0F, rather than stepping
// it round the toggle ring. Only pump-driven channels act on this; see
// PROTOCOL.md command `0x0F`.
//
// The payload is one of the option strings published in discovery, which are
// the CHANNEL_STATE_NAMES entries verbatim, so the state code is that name's
// index. Nothing is published optimistically: the Touchscreen broadcasts the
// resulting state via CMD 0x0B and that is what updates HA, so a command it
// declines to act on simply leaves the entity where it was.
static void handle_channel_mode_command(int channel_id, const char *payload, int payload_len)
{
    ESP_LOGI(TAG, "Channel %d mode command: %.*s", channel_id, payload_len, payload);

    int state = channel_state_parse(payload, payload_len, CHANNEL_STATE_COUNT);
    if (state < 0) {
        ESP_LOGE(TAG, "Unknown channel mode: %.*s", payload_len, payload);
        return;
    }

    // Pattern: 02 [SRC_HI] [SRC_LO] 00 50 80 00 0F 0E [HDR_CK] [CHANNEL] [STATE] [DATA_CK] 03
    // Channel is 1-based here, unlike the toggle command's 0-based index.
    uint8_t cmd[] = {
        0x02,             // START
        SELF_DEVICE_ID_HI, SELF_DEVICE_ID_LO,   // SOURCE: this firmware (Pool Controller ESP32)
        0x00, 0x50,       // DEST: Touchscreen
        0x80, 0x00,       // CONTROL
        0x0F, 0x0E,       // CMD, LEN
        0x00,             // HDR checksum, filled in by send_uart_command
        (uint8_t)channel_id,
        (uint8_t)state,
        (uint8_t)(channel_id + state),  // Data checksum
        0x03              // END
    };

    ESP_LOGI(TAG, "Setting channel %d to %s (0x%02X)", channel_id, CHANNEL_STATE_NAMES[state], state);
    send_uart_command(cmd, sizeof(cmd));
}

// Parse a wattage payload (a plain decimal integer, as HA's number entity
// sends). Returns false and logs on anything unparseable or out of range.
static bool parse_watts_payload(const char *payload, int payload_len, uint16_t *out_watts)
{
    char watts_str[16];
    if (payload_len <= 0 || payload_len >= (int)sizeof(watts_str)) {
        ESP_LOGE(TAG, "Power payload invalid length");
        return false;
    }
    memcpy(watts_str, payload, payload_len);
    watts_str[payload_len] = '\0';

    char *endptr;
    long watts = strtol(watts_str, &endptr, 10);
    if (endptr == watts_str || *endptr != '\0' || watts < 0 || watts > UINT16_MAX) {
        ESP_LOGE(TAG, "Invalid power value: \"%s\"", watts_str);
        return false;
    }

    *out_watts = (uint16_t)watts;
    return true;
}

// Set a channel's configured power estimate (Watts). This is local-only
// config (not a bus register), so there's no read-back — persist to NVS and
// republish the channel's state topic immediately. A value of 0 clears the
// manual estimate (e.g. once a channel's device starts reporting its own
// real power); see channel_power_get_effective.
static void handle_channel_power_command(int channel_id, const char *payload, int payload_len)
{
    uint16_t watts;
    if (!parse_watts_payload(payload, payload_len, &watts)) {
        return;
    }

    if (channel_power_set_configured((uint8_t)channel_id, watts) != ESP_OK) {
        return;
    }

    // Pass the global state directly rather than copying it onto the stack:
    // this handler runs on the default system event loop task, which this
    // project sizes at only 2304 bytes (CONFIG_ESP_SYSTEM_EVENT_TASK_STACK_SIZE)
    // — nowhere near enough for a ~3KB pool_state_t local. mqtt_publish_channel
    // is synchronous and non-blocking (JSON build + MQTT enqueue), so holding
    // the mutex for its duration is brief and safe.
    if (s_pool_state_mutex && xSemaphoreTake(s_pool_state_mutex, pdMS_TO_TICKS(MUTEX_TIMEOUT_MS)) == pdTRUE) {
        mqtt_publish_channel(&s_pool_state, (uint8_t)channel_id);
        xSemaphoreGive(s_pool_state_mutex);
    }
}

// Set the system baseline wattage — the idle draw not attributable to any
// channel. Local-only config like the per-channel estimate, so no bus write
// and no read-back; persist and republish immediately. Needs no pool state,
// hence no mutex.
static void handle_system_power_command(int index, const char *payload, int payload_len)
{
    uint16_t watts;
    if (!parse_watts_payload(payload, payload_len, &watts)) {
        return;
    }

    if (channel_power_set_system(watts) != ESP_OK) {
        return;
    }

    mqtt_publish_system_power();
}

// ======================================================
// Light Control
// ======================================================

static void handle_light_command(int zone, const char *payload, int payload_len)
{
    ESP_LOGI(TAG, "Light zone %d command: %.*s", zone, payload_len, payload);

    // HA's light entity sends ON/OFF; the parse is case-insensitive
    int parsed = channel_state_parse(payload, payload_len, OFF_AUTO_ON_COUNT);
    if (parsed < 0) {
        ESP_LOGE(TAG, "Invalid light command: %.*s (expected ON/OFF/AUTO)", payload_len, payload);
        return;
    }
    uint8_t state = (uint8_t)parsed;

    uint8_t reg_id = REG_ID_LIGHT_ZONE_STATE_0 + (zone - 1);

    // Build UART command
    // Pattern: 02 AC 1D FF FF 80 00 3A 0F 92 [REG_ID] 01 [STATE] [CHECKSUM] 03
    uint8_t cmd[] = {
        0x02,       // START
        SELF_DEVICE_ID_HI, SELF_DEVICE_ID_LO,   // SOURCE: this firmware (Pool Controller ESP32)
        0xFF, 0xFF, // DEST: Broadcast
        0x80, 0x00, // CONTROL
        0x3A, 0x0F, // CMD, LEN
        0x00,       // HDR checksum, filled in by send_uart_command
        reg_id,     // Register ID (light zone)
        0x01,       // Slot ID (state)
        state,      // State value (OFF/AUTO/ON)
        0x00,       // Checksum (calculated below)
        0x03        // END
    };

    // Calculate checksum (sum of bytes 10-12)
    cmd[13] = (reg_id + 0x01 + state) & 0xFF;

    ESP_LOGI(TAG, "Sending light zone %d %s command", zone, off_auto_on_name(state));
    send_uart_command(cmd, sizeof(cmd));
}

static void handle_light_color_command(int zone, const char *payload, int payload_len)
{
    ESP_LOGI(TAG, "Light zone %d color command: %.*s", zone, payload_len, payload);

    // Map the color name (an HA effect_list entry) back to its code in the
    // shared color table; the discovery effect list constrains what HA offers
    uint8_t color = 0;
    for (int i = 1; i < LIGHTING_COLOR_COUNT; i++) {
        if ((int)strlen(LIGHTING_COLOR_NAMES[i]) == payload_len &&
            strncmp(payload, LIGHTING_COLOR_NAMES[i], payload_len) == 0) {
            color = (uint8_t)i;
            break;
        }
    }
    if (color == 0) {
        ESP_LOGE(TAG, "Unknown light color: %.*s", payload_len, payload);
        return;
    }

    uint8_t reg_id = REG_ID_LIGHT_ZONE_COLOR_0 + (zone - 1);

    // Build UART command
    // Pattern: 02 AC 1D FF FF 80 00 3A 0F 92 [REG_ID] 01 [COLOR] [CHECKSUM] 03
    uint8_t cmd[] = {
        0x02,       // START
        SELF_DEVICE_ID_HI, SELF_DEVICE_ID_LO,   // SOURCE: this firmware (Pool Controller ESP32)
        0xFF, 0xFF, // DEST: Broadcast
        0x80, 0x00, // CONTROL
        0x3A, 0x0F, // CMD, LEN
        0x00,       // HDR checksum, filled in by send_uart_command
        reg_id,     // Register ID (light zone color)
        0x01,       // Slot ID
        color,      // Color code (shared color table)
        0x00,       // Checksum (calculated below)
        0x03        // END
    };

    // Calculate checksum (sum of bytes 10-12)
    cmd[13] = (reg_id + 0x01 + color) & 0xFF;

    ESP_LOGI(TAG, "Sending light zone %d color %s (0x%02X) command", zone,
             LIGHTING_COLOR_NAMES[color], color);
    send_uart_command(cmd, sizeof(cmd));
}

static void handle_light_resync_command(int zone, const char *payload, int payload_len)
{
    uint8_t zone_idx = zone - 1;

    // Build CMD 0x3C Light Resync broadcast
    // Pattern: 02 AC 1D FF FF 80 00 3C 0D 92 [ZONE_IDX] [CHECKSUM] 03
    // Checksum = zone_idx (only data byte)
    uint8_t cmd[] = {
        0x02,       // START
        SELF_DEVICE_ID_HI, SELF_DEVICE_ID_LO,   // SOURCE: this firmware (Pool Controller ESP32)
        0xFF, 0xFF, // DEST: Broadcast
        0x80, 0x00, // CONTROL
        0x3C, 0x0D, // CMD, LEN
        0x00,       // HDR checksum, filled in by send_uart_command
        zone_idx,   // Zone index (0-based)
        zone_idx,   // Checksum (= zone index)
        0x03        // END
    };

    ESP_LOGI(TAG, "Sending light zone %d resync command", zone);
    send_uart_command(cmd, sizeof(cmd));
}

// ======================================================
// Heater Control
// ======================================================

static void handle_heater_command(int index, const char *payload, int payload_len)
{
    ESP_LOGI(TAG, "Heater %d command: %.*s", index + 1, payload_len, payload);

    // State register per heater: Heater 1 = 0xE6, Heater 2 = 0xE9.
    uint8_t reg;
    if (index == 0) {
        reg = REG_ID_HEATER1_ONOFF;
    } else if (index == 1) {
        reg = REG_ID_HEATER2_ONOFF;
    } else {
        ESP_LOGW(TAG, "No state register known for heater %d", index + 1);
        return;
    }

    // Heaters are on/off only, so Auto is rejected along with anything else
    int parsed = channel_state_parse(payload, payload_len, OFF_AUTO_ON_COUNT);
    if (parsed != CHANNEL_STATE_OFF && parsed != CHANNEL_STATE_ON) {
        ESP_LOGE(TAG, "Invalid heater command: %.*s (expected ON/OFF)", payload_len, payload);
        return;
    }
    uint8_t state = (parsed == CHANNEL_STATE_ON) ? 0x01 : 0x00;

    // Build UART command
    // Pattern: 02 AC 1D FF FF 80 00 3A 0F 92 [REG] 00 [STATE] [CHECKSUM] 03
    // Checksum = reg + 0x00 + state
    uint8_t cmd[] = {
        0x02,             // START
        SELF_DEVICE_ID_HI, SELF_DEVICE_ID_LO,   // SOURCE: this firmware (Pool Controller ESP32)
        0xFF, 0xFF,       // DEST: Broadcast
        0x80, 0x00,       // CONTROL
        0x3A, 0x0F,       // CMD, LEN
        0x00,             // HDR checksum, filled in by send_uart_command
        reg,              // Register ID (heater state)
        0x00,             // Slot
        state,            // State (0x00=Off, 0x01=On)
        (reg + 0x00 + state) & 0xFF, // Checksum
        0x03              // END
    };

    ESP_LOGI(TAG, "Sending heater %d %s command", index + 1, state ? "ON" : "OFF");
    send_uart_command(cmd, sizeof(cmd));
}

// ======================================================
// Favourite Control
// ======================================================

static void handle_favourite_command(int index, const char *payload, int payload_len)
{
    ESP_LOGI(TAG, "Favourite command: %.*s", payload_len, payload);

    uint8_t value;
    if (strncmp(payload, "Pool", payload_len) == 0 && payload_len == 4) {
        value = FAVOURITE_POOL;
    } else if (strncmp(payload, "Spa", payload_len) == 0 && payload_len == 3) {
        value = FAVOURITE_SPA;
    } else if (strncmp(payload, "All Off", payload_len) == 0 && payload_len == 7) {
        value = FAVOURITE_ALL_OFF;
    } else if (strncmp(payload, "All Auto", payload_len) == 0 && payload_len == 8) {
        value = FAVOURITE_ALL_AUTO;
    } else if (strncmp(payload, "No Favourite", payload_len) == 0 && payload_len == 12) {
        // Status-only value (register 0x20 = 0xFF, no favourite active).
        // There is no bus command to deactivate a favourite: CMD 0x2A with
        // value 0xFF was tested and the controller ignores it.
        ESP_LOGI(TAG, "Ignoring 'No Favourite' selection (status-only)");
        return;
    } else {
        // Search enabled user favourites (indices 2–7 → values 0x02–0x07) by
        // the name discovery offers: the label, or "Favourite N" until it arrives
        value = 0xFF;
        if (s_pool_state_mutex &&
            xSemaphoreTake(s_pool_state_mutex, pdMS_TO_TICKS(500)) == pdTRUE) {
            for (int i = 2; i < MAX_FAVOURITES; i++) {
                const favourite_t *fav = &s_pool_state.favourites[i];
                if (!fav->enabled_valid || !fav->enabled) {
                    continue;
                }
                char fallback[24];
                const char *name = fav->name;
                if (!fav->name_valid || fav->name[0] == '\0') {
                    snprintf(fallback, sizeof(fallback), "Favourite %d", i - 1);
                    name = fallback;
                }
                if ((int)strlen(name) == payload_len &&
                    strncmp(payload, name, payload_len) == 0) {
                    value = (uint8_t)i;
                    break;
                }
            }
            xSemaphoreGive(s_pool_state_mutex);
        }
        if (value == 0xFF) {
            ESP_LOGE(TAG, "Unknown favourite: %.*s", payload_len, payload);
            return;
        }
    }

    // Build CMD 0x2A to Touchscreen (0x0050)
    // Pattern: 02 AC 1D 00 50 80 00 2A 0D D2 [VALUE] [CHECKSUM] 03
    // Checksum = value (only data byte)
    uint8_t cmd[] = {
        0x02,       // START
        SELF_DEVICE_ID_HI, SELF_DEVICE_ID_LO,   // SOURCE: this firmware (Pool Controller ESP32)
        0x00, 0x50, // DEST: Touchscreen
        0x80, 0x00, // CONTROL
        0x2A, 0x0D, // CMD, LEN
        0x00,       // HDR checksum, filled in by send_uart_command
        value,      // Favourite value
        value,      // Checksum (= value)
        0x03        // END
    };

    ESP_LOGI(TAG, "Sending favourite command 0x%02X", value);
    send_uart_command(cmd, sizeof(cmd));
}

// ======================================================
// Mode Control
// ======================================================

static void handle_mode_command(int index, const char *payload, int payload_len)
{
    ESP_LOGI(TAG, "Mode command: %.*s", payload_len, payload);

    uint8_t mode_value;
    if (payload_len == 4 && strncmp(payload, "Pool", 4) == 0) {
        mode_value = MODE_POOL;
    } else if (payload_len == 3 && strncmp(payload, "Spa", 3) == 0) {
        mode_value = MODE_SPA;
    } else {
        ESP_LOGE(TAG, "Invalid mode command: %.*s (expected Pool/Spa)", payload_len, payload);
        return;
    }

    // CMD 0x15 toggles the mode, so a request for the current mode would
    // switch to the other one. Only send when the mode is known and differs.
    bool mode_valid = false;
    uint8_t current_mode = 0;
    if (s_pool_state_mutex &&
        xSemaphoreTake(s_pool_state_mutex, pdMS_TO_TICKS(500)) == pdTRUE) {
        mode_valid = s_pool_state.mode_valid;
        current_mode = s_pool_state.mode;
        xSemaphoreGive(s_pool_state_mutex);
    }
    if (!mode_valid) {
        ESP_LOGW(TAG, "Ignoring mode command: current mode not yet known");
        return;
    }
    if (current_mode == mode_value) {
        ESP_LOGI(TAG, "Already in %.*s mode, not sending", payload_len, payload);
        return;
    }

    // Build CMD 0x15 Mode Toggle broadcast, in the form with no data that the
    // Connect 8/10's Pool/Spa button sends
    // Pattern: 02 AC 1D FF FF 00 00 15 0B E9 03
    uint8_t cmd[] = {
        0x02,       // START
        SELF_DEVICE_ID_HI, SELF_DEVICE_ID_LO,   // SOURCE: this firmware (Pool Controller ESP32)
        0xFF, 0xFF, // DEST: Broadcast
        0x00, 0x00, // CONTROL: frame with no data
        0x15, 0x0B, // CMD, LEN
        0x00,       // HDR checksum, filled in by send_uart_command
        0x03        // END
    };

    ESP_LOGI(TAG, "Sending mode toggle, to switch to %s", mode_value == MODE_POOL ? "Pool" : "Spa");
    send_uart_command(cmd, sizeof(cmd));
}

// ======================================================
// Temperature Setpoint Control
// ======================================================

static void handle_temperature_command(bool is_pool, const char *payload, int payload_len)
{
    // Parse temperature value (Celsius)
    char temp_str[16];
    if (payload_len >= sizeof(temp_str)) {
        ESP_LOGE(TAG, "Temperature payload too long");
        return;
    }
    memcpy(temp_str, payload, payload_len);
    temp_str[payload_len] = '\0';

    char *endptr;
    long temp_parsed = strtol(temp_str, &endptr, 10);
    if (endptr == temp_str || *endptr != '\0') {
        ESP_LOGE(TAG, "Invalid temperature value: \"%s\"", temp_str);
        return;
    }
    ESP_LOGI(TAG, "%s setpoint command: %ld°C", is_pool ? "Pool" : "Spa", temp_parsed);

    // Validate temperature range (Celsius)
    if (temp_parsed < TEMP_SETPOINT_MIN_C || temp_parsed > TEMP_SETPOINT_MAX_C) {
        ESP_LOGE(TAG, "Temperature out of range: %ld°C (valid: %d-%d)",
                 temp_parsed, TEMP_SETPOINT_MIN_C, TEMP_SETPOINT_MAX_C);
        return;
    }
    int32_t temp_c = (int32_t)temp_parsed;  // safe: range-checked above

    // Build UART command
    // Pattern: 02 AC 1D FF FF 80 00 19 0F 71 [TARGET] [TEMP_C] [TEMP_C] [CHECKSUM] 03
    // TARGET: 0x01=Pool, 0x02=Spa
    // Temperature byte is repeated as part of the message format
    // Checksum = TARGET + TEMP_C + TEMP_C
    uint8_t target = is_pool ? 0x01 : 0x02;
    uint8_t temp_byte = (uint8_t)temp_c;
    uint8_t checksum = (target + temp_byte + temp_byte) & 0xFF;

    uint8_t cmd[] = {
        0x02,             // START
        SELF_DEVICE_ID_HI, SELF_DEVICE_ID_LO,   // SOURCE: this firmware (Pool Controller ESP32)
        0xFF, 0xFF,       // DEST: Broadcast
        0x80, 0x00,       // CONTROL
        0x19, 0x0F,       // CMD, LEN
        0x00,             // HDR checksum, filled in by send_uart_command
        target,           // Target (0x01=Pool, 0x02=Spa)
        temp_byte,        // Temperature °C
        temp_byte,        // Temperature °C (repeated)
        checksum,         // Checksum
        0x03              // END
    };

    ESP_LOGI(TAG, "Setting %s setpoint to %" PRId32 "°C", is_pool ? "pool" : "spa", temp_c);
    send_uart_command(cmd, sizeof(cmd));

    // Read the setpoint back: on many installs nothing else republishes it, so
    // this is what carries the new value through to Home Assistant.
    register_requester_read_back(
        is_pool ? REG_ID_HEATER1_POOL_SETPOINT : REG_ID_HEATER1_SPA_SETPOINT, 0x00);
}

// Per-heater setpoint write.
//  - Heater 1 (index 0): the system pool/spa setpoint command (CMD 0x19).
//  - Heater 2 (index 1): register write (CMD 0x3A) to 0xEA (pool) / 0xEB (spa).
static void handle_heater_setpoint_command(int index, bool is_pool,
                                           const char *payload, int payload_len)
{
    if (index == 0) {
        handle_temperature_command(is_pool, payload, payload_len);
        return;
    }
    // index == 1 (Heater 2): register write to 0xEA (pool) / 0xEB (spa).

    // Parse temperature value (Celsius)
    char temp_str[16];
    if (payload_len >= (int)sizeof(temp_str)) {
        ESP_LOGE(TAG, "Temperature payload too long");
        return;
    }
    memcpy(temp_str, payload, payload_len);
    temp_str[payload_len] = '\0';

    char *endptr;
    long temp_parsed = strtol(temp_str, &endptr, 10);
    if (endptr == temp_str || *endptr != '\0') {
        ESP_LOGE(TAG, "Invalid temperature value: \"%s\"", temp_str);
        return;
    }
    if (temp_parsed < TEMP_SETPOINT_MIN_C || temp_parsed > TEMP_SETPOINT_MAX_C) {
        ESP_LOGE(TAG, "Temperature out of range: %ld°C (valid: %d-%d)",
                 temp_parsed, TEMP_SETPOINT_MIN_C, TEMP_SETPOINT_MAX_C);
        return;
    }

    uint8_t reg  = is_pool ? REG_ID_HEATER2_POOL_SETPOINT : REG_ID_HEATER2_SPA_SETPOINT;
    uint8_t slot = 0x00;
    uint8_t val  = (uint8_t)temp_parsed;

    // Pattern: 02 AC 1D FF FF 80 00 3A 0F 92 [REG] [SLOT] [VAL] [CHECKSUM] 03
    uint8_t cmd[] = {
        0x02,             // START
        SELF_DEVICE_ID_HI, SELF_DEVICE_ID_LO,   // SOURCE: this firmware (Pool Controller ESP32)
        0xFF, 0xFF,       // DEST: Broadcast
        0x80, 0x00,       // CONTROL
        0x3A, 0x0F,       // CMD, LEN (register write)
        0x00,             // HDR checksum, filled in by send_uart_command
        reg,              // Register ID
        slot,             // Slot
        val,              // Value °C
        (reg + slot + val) & 0xFF, // Checksum
        0x03              // END
    };

    ESP_LOGI(TAG, "Setting Heater 2 %s setpoint to %ld°C", is_pool ? "pool" : "spa", temp_parsed);
    send_uart_command(cmd, sizeof(cmd));

    register_requester_read_back(reg, slot);
}

static void handle_heater_pool_setpoint_command(int index, const char *payload, int payload_len)
{
    handle_heater_setpoint_command(index, true, payload, payload_len);
}

static void handle_heater_spa_setpoint_command(int index, const char *payload, int payload_len)
{
    handle_heater_setpoint_command(index, false, payload, payload_len);
}

// ======================================================
// Chlorinator Setpoints
// ======================================================

// pH or ORP setpoint request (CMD 0x1E). Nothing is read back: the
// chlorinator reports the value it took in its next CMD 0x1D cycle (~60 s),
// and that is what updates the state.
static void handle_chlor_setpoint_command(uint8_t slot, const char *payload, int payload_len)
{
    const bool is_ph = slot == CHLOR_SLOT_PH;
    const char *what = is_ph ? "pH" : "ORP";

    char value_str[16];
    if (payload_len <= 0 || payload_len >= (int)sizeof(value_str)) {
        ESP_LOGE(TAG, "Invalid %s setpoint payload length", what);
        return;
    }
    memcpy(value_str, payload, payload_len);
    value_str[payload_len] = '\0';

    // Home Assistant sends the number as decimal text, e.g. "7.4" or "670".
    char *endptr;
    double parsed = strtod(value_str, &endptr);
    if (endptr == value_str || *endptr != '\0') {
        ESP_LOGE(TAG, "Invalid %s setpoint value: \"%s\"", what, value_str);
        return;
    }

    // Range-check before converting to wire units (pH x 10, or mV); the
    // negated comparison also rejects NaN.
    const double min = is_ph ? CHLOR_PH_SETPOINT_MIN : CHLOR_ORP_SETPOINT_MIN_MV;
    const double max = is_ph ? CHLOR_PH_SETPOINT_MAX : CHLOR_ORP_SETPOINT_MAX_MV;
    if (!(parsed >= min && parsed <= max)) {
        ESP_LOGE(TAG, "%s setpoint out of range: \"%s\" (valid: %g-%g)", what, value_str, min, max);
        return;
    }
    // Round to the nearest step the Touchscreen offers: 0.1 pH (one wire unit)
    // or 5 mV. The range limits are whole steps, so rounding stays in range.
    const double scale = is_ph ? CHLOR_PH_SCALE : 1;
    const int step = is_ph ? 1 : CHLOR_ORP_SETPOINT_STEP_MV;
    uint16_t value = (uint16_t)((int)(parsed * scale / step + 0.5) * step);
    uint8_t lo = value & 0xFF;
    uint8_t hi = value >> 8;

    // Pattern: 02 AC 1D FF FF 80 00 1E 0F 76 [SLOT] [VAL_LO] [VAL_HI] [CHECKSUM] 03
    uint8_t cmd[] = {
        0x02,             // START
        SELF_DEVICE_ID_HI, SELF_DEVICE_ID_LO,   // SOURCE: this firmware (Pool Controller ESP32)
        0xFF, 0xFF,       // DEST: Broadcast
        0x80, 0x00,       // CONTROL
        0x1E, 0x0F,       // CMD, LEN
        0x00,             // HDR checksum, filled in by send_uart_command
        slot,             // Slot (0x01=pH, 0x02=ORP)
        lo, hi,           // Value (little-endian)
        (uint8_t)(slot + lo + hi), // Checksum
        0x03              // END
    };

    if (is_ph) {
        ESP_LOGI(TAG, "Requesting chlorinator pH setpoint %.1f", value / (double)CHLOR_PH_SCALE);
    } else {
        ESP_LOGI(TAG, "Requesting chlorinator ORP setpoint %d mV", value);
    }
    send_uart_command(cmd, sizeof(cmd));
}

static void handle_ph_setpoint_command(int index, const char *payload, int payload_len)
{
    handle_chlor_setpoint_command(CHLOR_SLOT_PH, payload, payload_len);
}

static void handle_orp_setpoint_command(int index, const char *payload, int payload_len)
{
    handle_chlor_setpoint_command(CHLOR_SLOT_ORP, payload, payload_len);
}

// ======================================================
// Valve Control
// ======================================================

static void handle_valve_command(int valve_num, const char *payload, int payload_len)
{
    ESP_LOGI(TAG, "Valve %d command: %.*s", valve_num, payload_len, payload);

    int parsed = channel_state_parse(payload, payload_len, OFF_AUTO_ON_COUNT);
    if (parsed < 0) {
        ESP_LOGE(TAG, "Invalid valve command: %.*s (expected Off/Auto/On)", payload_len, payload);
        return;
    }
    uint8_t state = (uint8_t)parsed;

    // Build UART command
    // Pattern: 02 AC 1D FF FF 80 00 28 0E 7F [VALVE_IDX] [STATE] [CHECKSUM] 03
    // Checksum = (valve_idx + state) & 0xFF
    uint8_t valve_idx = valve_num - 1;
    uint8_t cmd[] = {
        0x02,       // START
        SELF_DEVICE_ID_HI, SELF_DEVICE_ID_LO,   // SOURCE: this firmware (Pool Controller ESP32)
        0xFF, 0xFF, // DEST: Broadcast
        0x80, 0x00, // CONTROL
        0x28, 0x0E, // CMD, LEN
        0x00,       // HDR checksum, filled in by send_uart_command
        valve_idx,         // Valve index (0-based)
        state,             // Target state (0=Off, 1=Auto, 2=On)
        (valve_idx + state) & 0xFF, // Data checksum
        0x03               // END
    };

    ESP_LOGI(TAG, "Setting valve %d to %s", valve_num, off_auto_on_name(state));
    send_uart_command(cmd, sizeof(cmd));
}


// ======================================================
// Device Management
// ======================================================

static void handle_update_install_command(int index, const char *payload, int payload_len)
{
    ESP_LOGI(TAG, "Firmware install requested via MQTT");
    firmware_update_start_install(NULL);  // HA update entity installs latest
}

static void handle_update_check_command(int index, const char *payload, int payload_len)
{
    ESP_LOGI(TAG, "Firmware update check requested via MQTT");
    firmware_update_request_check();  // wakes the check task; runs async
}

static void handle_reboot_command(int index, const char *payload, int payload_len)
{
    ESP_LOGI(TAG, "Reboot requested via MQTT");
    vTaskDelay(pdMS_TO_TICKS(TASK_DELAY_MS));  // let the log flush
    esp_restart();
}

static void handle_ha_reset_command(int index, const char *payload, int payload_len)
{
    ESP_LOGW(TAG, "Home Assistant entity reset requested via MQTT");
    mqtt_discovery_reset_start();
}

// ======================================================
// Command Table
// ======================================================

typedef void (*command_handler_t)(int index, const char *payload, int payload_len);

// One command topic, under "pool/<device id>/". A pattern holds at most one
// %d, which takes each value from first to last: one subscription per value,
// and the handler gets the matched value as its index. A pattern without a %d
// has the range 0-0, and its handler gets index 0.
typedef struct {
    const char *pattern;
    int first;
    int last;
    command_handler_t handler;
} command_t;

static const command_t COMMANDS[] = {
    {"channel/%d/set",              1, MAX_CHANNELS,    handle_channel_command},
    {"channel/%d/power/set",        1, MAX_CHANNELS,    handle_channel_power_command},
    {"channel/%d/mode/set",         1, MAX_CHANNELS,    handle_channel_mode_command},
    {"light/%d/set",                1, MAX_LIGHT_ZONES, handle_light_command},
    {"light/%d/color/set",          1, MAX_LIGHT_ZONES, handle_light_color_command},
    {"light/%d/resync",             1, MAX_LIGHT_ZONES, handle_light_resync_command},
    {"heater/%d/set",               0, MAX_HEATERS - 1, handle_heater_command},
    {"heater/%d/pool_setpoint/set", 0, MAX_HEATERS - 1, handle_heater_pool_setpoint_command},
    {"heater/%d/spa_setpoint/set",  0, MAX_HEATERS - 1, handle_heater_spa_setpoint_command},
    {"valve/%d/set",                1, MAX_VALVE_SLOTS, handle_valve_command},
    {"chlorinator/ph_setpoint/set", 0, 0,               handle_ph_setpoint_command},
    {"chlorinator/orp_setpoint/set",0, 0,               handle_orp_setpoint_command},
    {"system/power/set",            0, 0,               handle_system_power_command},
    {"mode/set",                    0, 0,               handle_mode_command},
    {"favourite/set",               0, 0,               handle_favourite_command},
    {"update/install",              0, 0,               handle_update_install_command},
    {"update/check",                0, 0,               handle_update_check_command},
    {"reboot",                      0, 0,               handle_reboot_command},
    {"ha_reset",                    0, 0,               handle_ha_reset_command},
};
#define COMMAND_COUNT (sizeof(COMMANDS) / sizeof(COMMANDS[0]))

// Digits accepted for a %d: enough for any index, few enough not to overflow
#define COMMAND_INDEX_MAX_DIGITS 4

// Match `suffix` (`len` bytes) against a pattern. A %d matches 1 to
// COMMAND_INDEX_MAX_DIGITS decimal digits, stored in *index (0 if the pattern
// has none).
static bool command_matches(const char *pattern, const char *suffix, int len, int *index)
{
    int pos = 0;
    *index = 0;
    for (const char *p = pattern; *p; p++) {
        if (p[0] == '%' && p[1] == 'd') {
            int digits = 0;
            while (pos < len && suffix[pos] >= '0' && suffix[pos] <= '9') {
                if (++digits > COMMAND_INDEX_MAX_DIGITS) {
                    return false;
                }
                *index = *index * 10 + (suffix[pos++] - '0');
            }
            if (digits == 0) {
                return false;
            }
            p++;  // past the 'd'
        } else if (pos >= len || suffix[pos++] != *p) {
            return false;
        }
    }
    return pos == len;
}

// ======================================================
// Subscription and Dispatch
// ======================================================

void mqtt_commands_subscribe(void)
{
    char topic[MQTT_TOPIC_MAX];
    for (size_t i = 0; i < COMMAND_COUNT; i++) {
        const command_t *cmd = &COMMANDS[i];
        for (int n = cmd->first; n <= cmd->last; n++) {
            // A pattern without a %d ignores n (its range is just 0)
            mqtt_topic(topic, sizeof(topic), cmd->pattern, n);
            mqtt_subscribe(topic, 0);
        }
    }
    ESP_LOGI(TAG, "Subscribed to command topics");
}

void mqtt_handle_command(const char *topic, int topic_len, const char *data, int data_len)
{
    int len;
    const char *suffix = mqtt_topic_suffix(topic, topic_len, &len);
    if (!suffix) {
        ESP_LOGW(TAG, "Topic does not match device ID: %.*s", topic_len, topic);
        return;
    }

    for (size_t i = 0; i < COMMAND_COUNT; i++) {
        const command_t *cmd = &COMMANDS[i];
        int index;
        if (!command_matches(cmd->pattern, suffix, len, &index)) {
            continue;
        }
        if (index < cmd->first || index > cmd->last) {
            ESP_LOGE(TAG, "Ignoring %.*s: %d is outside %d-%d",
                     len, suffix, index, cmd->first, cmd->last);
            return;
        }
        cmd->handler(index, data, data_len);
        return;
    }
    ESP_LOGW(TAG, "Unknown command topic: %.*s", len, suffix);
}
