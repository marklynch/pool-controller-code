#include "mqtt_commands.h"
#include "config.h"
#include "message_decoder.h"
#include "mqtt_poolclient.h"
#include "mqtt_publish.h"
#include "pool_state.h"
#include "bus.h"
#include "framing.h"
#include "register_requester.h"
#include "channel_power.h"
#include "esp_log.h"
#include <string.h>
#include <stdlib.h>
#include <ctype.h>
#include <inttypes.h>

static const char *TAG = "MQTT_COMMANDS";

// ======================================================
// UART Command Helpers
// ======================================================

// Largest payload any command here carries (a register write: register,
// slot, value). Keeps the frame buffer small: some of these handlers run on
// tasks with little stack.
#define COMMAND_PAYLOAD_MAX 3

// Send a command frame from this firmware to `dst`. A NULL payload sends a
// frame with no data (see framing_build).
static void send_command(uint16_t dst, uint8_t cmd, const uint8_t *payload, int n)
{
    uint8_t frame[FRAMING_MIN_DATA_LEN + COMMAND_PAYLOAD_MAX];
    int len = framing_build(dst, cmd, payload, n, frame, sizeof(frame));
    if (len < 0 || bus_send_bytes(frame, len) < 0) {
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

    if (channel_idx >= MAX_CHANNELS) {
        ESP_LOGE(TAG, "Channel %d out of range", channel_id);
        return;
    }

    // CMD 0x10 Channel Toggle broadcast: [channel index, 0-based]
    const uint8_t data[] = {channel_idx};

    ESP_LOGI(TAG, "Toggling channel %d", channel_id);
    send_command(0xFFFF, 0x10, data, sizeof(data));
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

    // CMD 0x0F Set Channel State to the Touchscreen: [channel, state]. The
    // channel is 1-based here, unlike the toggle command's 0-based index.
    const uint8_t data[] = {(uint8_t)channel_id, (uint8_t)state};

    ESP_LOGI(TAG, "Setting channel %d to %s (0x%02X)", channel_id, CHANNEL_STATE_NAMES[state], state);
    send_command(0x0050, 0x0F, data, sizeof(data));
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
static void handle_system_power_command(const char *payload, int payload_len)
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

    // CMD 0x3A Register Write broadcast: [light zone register, slot 1, state]
    const uint8_t data[] = {reg_id, 0x01, state};

    ESP_LOGI(TAG, "Sending light zone %d %s command", zone, off_auto_on_name(state));
    send_command(0xFFFF, FRAMING_CMD_REGISTER_WRITE, data, sizeof(data));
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

    // CMD 0x3A Register Write broadcast: [light color register, slot 1, color code]
    const uint8_t data[] = {reg_id, 0x01, color};

    ESP_LOGI(TAG, "Sending light zone %d color %s (0x%02X) command", zone,
             LIGHTING_COLOR_NAMES[color], color);
    send_command(0xFFFF, FRAMING_CMD_REGISTER_WRITE, data, sizeof(data));
}

static void handle_light_resync_command(int zone)
{
    uint8_t zone_idx = zone - 1;

    // CMD 0x3C Light Resync broadcast: [zone index, 0-based]
    const uint8_t data[] = {zone_idx};

    ESP_LOGI(TAG, "Sending light zone %d resync command", zone);
    send_command(0xFFFF, 0x3C, data, sizeof(data));
}

// ======================================================
// Heater Control
// ======================================================

static void handle_heater_command(const char *payload, int payload_len, int index)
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

    // CMD 0x3A Register Write broadcast: [heater state register, slot 0, state]
    const uint8_t data[] = {reg, 0x00, state};

    ESP_LOGI(TAG, "Sending heater %d %s command", index + 1, state ? "ON" : "OFF");
    send_command(0xFFFF, FRAMING_CMD_REGISTER_WRITE, data, sizeof(data));
}

// ======================================================
// Favourite Control
// ======================================================

static void handle_favourite_command(const char *payload, int payload_len)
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

    // CMD 0x2A Favourite to the Touchscreen: [favourite value]
    const uint8_t data[] = {value};

    ESP_LOGI(TAG, "Sending favourite command 0x%02X", value);
    send_command(0x0050, 0x2A, data, sizeof(data));
}

// ======================================================
// Mode Control
// ======================================================

static void handle_mode_command(const char *payload, int payload_len)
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

    // CMD 0x15 Mode Toggle broadcast, in the form with no data that the
    // Connect 8/10's Pool/Spa button sends
    ESP_LOGI(TAG, "Sending mode toggle, to switch to %s", mode_value == MODE_POOL ? "Pool" : "Spa");
    send_command(0xFFFF, 0x15, NULL, 0);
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

    // CMD 0x19 Temp Set broadcast: [target (0x01=Pool, 0x02=Spa), °C, °C].
    // The temperature byte is repeated as part of the message format.
    uint8_t target = is_pool ? 0x01 : 0x02;
    uint8_t temp_byte = (uint8_t)temp_c;
    const uint8_t data[] = {target, temp_byte, temp_byte};

    ESP_LOGI(TAG, "Setting %s setpoint to %" PRId32 "°C", is_pool ? "pool" : "spa", temp_c);
    send_command(0xFFFF, 0x19, data, sizeof(data));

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

    // CMD 0x3A Register Write broadcast: [setpoint register, slot, °C]
    const uint8_t data[] = {reg, slot, val};

    ESP_LOGI(TAG, "Setting Heater 2 %s setpoint to %ld°C", is_pool ? "pool" : "spa", temp_parsed);
    send_command(0xFFFF, FRAMING_CMD_REGISTER_WRITE, data, sizeof(data));

    register_requester_read_back(reg, slot);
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

    // CMD 0x1E Chlorinator Setpoint broadcast: [slot (0x01=pH, 0x02=ORP),
    // value, little-endian]
    const uint8_t data[] = {slot, lo, hi};

    if (is_ph) {
        ESP_LOGI(TAG, "Requesting chlorinator pH setpoint %.1f", value / (double)CHLOR_PH_SCALE);
    } else {
        ESP_LOGI(TAG, "Requesting chlorinator ORP setpoint %d mV", value);
    }
    send_command(0xFFFF, 0x1E, data, sizeof(data));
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

    // CMD 0x28 Valve Control broadcast: [valve index (0-based), state (0=Off, 1=Auto, 2=On)]
    uint8_t valve_idx = valve_num - 1;
    const uint8_t data[] = {valve_idx, state};

    ESP_LOGI(TAG, "Setting valve %d to %s", valve_num, off_auto_on_name(state));
    send_command(0xFFFF, 0x28, data, sizeof(data));
}

// ======================================================
// Main Command Handler
// ======================================================

void mqtt_handle_command(const char *topic, int topic_len, const char *data, int data_len)
{
    // esp-mqtt topics aren't NUL-terminated. Parse a terminated copy, so
    // strtol, the prefix compares and the %s logs below stay inside the topic.
    // Sized like the subscribed topics (mqtt_poolclient.c).
    char topic_buf[128];
    if (topic_len <= 0 || topic_len >= (int)sizeof(topic_buf)) {
        ESP_LOGW(TAG, "Ignoring command topic of length %d", topic_len);
        return;
    }
    memcpy(topic_buf, topic, topic_len);
    topic_buf[topic_len] = '\0';
    topic = topic_buf;

    // Get device ID for topic matching
    char device_id[32];
    mqtt_get_device_id(device_id, sizeof(device_id));

    // Build expected topic prefix
    char topic_prefix[64];
    snprintf(topic_prefix, sizeof(topic_prefix), "pool/%s/", device_id);
    int prefix_len = strlen(topic_prefix);

    // Check if topic matches our device
    if (topic_len < prefix_len || strncmp(topic, topic_prefix, prefix_len) != 0) {
        ESP_LOGW(TAG, "Topic does not match device ID");
        return;
    }

    // Extract command part (after device prefix)
    const char *cmd_topic = topic + prefix_len;
    int cmd_topic_len = topic_len - prefix_len;

    // Parse command type
    if (strncmp(cmd_topic, "channel/", 8) == 0 && cmd_topic_len > 12) {
        // Extract channel number (formats: "channel/N/set", "channel/N/power/set",
        // "channel/N/mode/set")
        char *endptr;
        int channel = (int)strtol(cmd_topic + 8, &endptr, 10);
        if (endptr == cmd_topic + 8 || *endptr != '/') {
            ESP_LOGE(TAG, "Invalid channel topic format: %s", cmd_topic);
            return;
        }
        if (channel < 1 || channel > MAX_CHANNELS) {
            ESP_LOGE(TAG, "Invalid channel number: %d", channel);
            return;
        }
        int suffix_len = cmd_topic_len - (int)(endptr - cmd_topic);
        if (suffix_len == 4 && strncmp(endptr, "/set", 4) == 0) {
            handle_channel_command(channel, data, data_len);
        } else if (suffix_len == 10 && strncmp(endptr, "/power/set", 10) == 0) {
            handle_channel_power_command(channel, data, data_len);
        } else if (suffix_len == 9 && strncmp(endptr, "/mode/set", 9) == 0) {
            handle_channel_mode_command(channel, data, data_len);
        } else {
            ESP_LOGE(TAG, "Invalid channel topic format: %s", cmd_topic);
        }
    }
    else if (strncmp(cmd_topic, "light/", 6) == 0 && cmd_topic_len > 10) {
        // Extract zone number (formats: "light/N/set", "light/N/color/set",
        // "light/N/resync")
        char *endptr;
        int zone = (int)strtol(cmd_topic + 6, &endptr, 10);
        if (endptr == cmd_topic + 6 || *endptr != '/') {
            ESP_LOGE(TAG, "Invalid light topic format: %s", cmd_topic);
            return;
        }
        if (zone < 1 || zone > MAX_LIGHT_ZONES) {
            ESP_LOGE(TAG, "Invalid light zone: %d", zone);
            return;
        }
        int suffix_len = cmd_topic_len - (int)(endptr - cmd_topic);
        if (suffix_len == 4 && strncmp(endptr, "/set", 4) == 0) {
            handle_light_command(zone, data, data_len);
        } else if (suffix_len == 10 && strncmp(endptr, "/color/set", 10) == 0) {
            handle_light_color_command(zone, data, data_len);
        } else if (suffix_len == 7 && strncmp(endptr, "/resync", 7) == 0) {
            handle_light_resync_command(zone);
        } else {
            ESP_LOGE(TAG, "Invalid light topic format: %s", cmd_topic);
        }
    }
    else if (strncmp(cmd_topic, "valve/", 6) == 0 && cmd_topic_len > 8) {
        // Extract valve number (format: "valve/N/set")
        char *endptr;
        int valve = (int)strtol(cmd_topic + 6, &endptr, 10);
        if (endptr == cmd_topic + 6 || *endptr != '/') {
            ESP_LOGE(TAG, "Invalid valve topic format: %s", cmd_topic);
            return;
        }
        if (valve >= 1 && valve <= MAX_VALVE_SLOTS) {
            handle_valve_command(valve, data, data_len);
        } else {
            ESP_LOGE(TAG, "Invalid valve number: %d", valve);
        }
    }
    else if (strncmp(cmd_topic, "heater/", 7) == 0) {
        // Suffixes: "/set" (on/off), "/pool_setpoint/set", "/spa_setpoint/set"
        char *endptr;
        int idx = (int)strtol(cmd_topic + 7, &endptr, 10);
        int suffix_len = cmd_topic_len - (int)(endptr - cmd_topic);
        if (endptr == cmd_topic + 7 || idx < 0 || idx >= MAX_HEATERS) {
            ESP_LOGE(TAG, "Invalid heater topic: %s", cmd_topic);
        } else if (suffix_len == 4 && strncmp(endptr, "/set", 4) == 0) {
            handle_heater_command(data, data_len, idx);
        } else if (suffix_len == 18 && strncmp(endptr, "/pool_setpoint/set", 18) == 0) {
            handle_heater_setpoint_command(idx, true, data, data_len);
        } else if (suffix_len == 17 && strncmp(endptr, "/spa_setpoint/set", 17) == 0) {
            handle_heater_setpoint_command(idx, false, data, data_len);
        } else {
            ESP_LOGE(TAG, "Invalid heater topic: %s", cmd_topic);
        }
    }
    else if (strcmp(cmd_topic, "chlorinator/ph_setpoint/set") == 0) {
        handle_chlor_setpoint_command(CHLOR_SLOT_PH, data, data_len);
    }
    else if (strcmp(cmd_topic, "chlorinator/orp_setpoint/set") == 0) {
        handle_chlor_setpoint_command(CHLOR_SLOT_ORP, data, data_len);
    }
    else if (strncmp(cmd_topic, "system/power/set", 16) == 0) {
        handle_system_power_command(data, data_len);
    }
    else if (strncmp(cmd_topic, "mode/set", 8) == 0) {
        handle_mode_command(data, data_len);
    }
    else if (strncmp(cmd_topic, "favourite/set", 13) == 0) {
        handle_favourite_command(data, data_len);
    }
    else {
        ESP_LOGW(TAG, "Unknown command topic: %.*s", cmd_topic_len, cmd_topic);
    }
}
