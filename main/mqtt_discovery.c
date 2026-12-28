#include "mqtt_discovery.h"
#include "config.h"
#include "mqtt_poolclient.h"
#include "mqtt_topic.h"
#include "message_decoder.h"
#include "pool_state.h"
#include "device_serial.h"
#include "wifi_provisioning.h"
#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_system.h"
#include "cJSON.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdarg.h>
#include <stdatomic.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *TAG = "MQTT_DISCOVERY";

// Prefix of the unique_id, which is the entity's registry key: it is keyed on
// the MAC suffix and the entity's role only, and must never change for an
// entity that already exists in Home Assistant.
#define DISCOVERY_ID_PREFIX "pool_controller"

// Prefix of the entity_id Home Assistant is asked to use, giving every entity
// the form `<component>.pool_control_<mac>_<role>`.
#define ENTITY_ID_PREFIX "pool_control"

// Add an entity's identity fields.
//
// `unique_id` is the registry key. The entity_id is built separately from
// `slug` so that it stays consistent across entity types even where the
// unique_id's historic spelling differs (e.g. `ch5` vs `channel_5`).
//
// Home Assistant needs to be told the entity_id explicitly: left to itself it
// derives one from the area, the device name and the entity name (see
// `_async_generate_entity_id`), which both varies with those mutable names and
// repeats the device name we already carry in the id. The key that carries it
// changed in HA 2026.4 — `object_id` before, `default_entity_id` after — so
// publish both, naming the same entity_id either way. Unknown keys are dropped
// by the discovery schema (`extra=vol.REMOVE_EXTRA`), so neither upsets the
// version that doesn't use it.
static void add_entity_ids(cJSON *root, const char *component, const char *mac_suffix,
                           const char *unique_id, const char *slug)
{
    // HA slugifies the entity_id anyway; lowercasing here keeps what we publish
    // identical to what it registers.
    char mac_lower[DEVICE_MAC_SUFFIX_LEN];
    size_t i = 0;
    for (; i < sizeof(mac_lower) - 1 && mac_suffix[i] != '\0'; i++) {
        mac_lower[i] = (char)tolower((unsigned char)mac_suffix[i]);
    }
    mac_lower[i] = '\0';

    char object_id[96];
    snprintf(object_id, sizeof(object_id), ENTITY_ID_PREFIX "_%s_%s", mac_lower, slug);

    char default_entity_id[128];
    snprintf(default_entity_id, sizeof(default_entity_id), "%s.%s", component, object_id);

    cJSON_AddStringToObject(root, "unique_id", unique_id);
    cJSON_AddStringToObject(root, "object_id", object_id);
    cJSON_AddStringToObject(root, "default_entity_id", default_entity_id);
}

// Build a device cJSON object (caller must not free separately — embed in root)
static cJSON *build_device_cjson(const char *device_id, const char *mac_suffix)
{
    char serial[DEVICE_SERIAL_LEN];
    device_get_serial(serial, sizeof(serial));

    char mac_str[DEVICE_MAC_STRING_LEN];
    device_get_mac_string(mac_str, sizeof(mac_str));

    const esp_app_desc_t *app = esp_app_get_description();
    const char *hostname = wifi_get_mdns_hostname();

    cJSON *device = cJSON_CreateObject();

    // identifiers: ["<device_id>"]
    cJSON *identifiers = cJSON_CreateArray();
    cJSON_AddItemToArray(identifiers, cJSON_CreateString(device_id));
    cJSON_AddItemToObject(device, "identifiers", identifiers);

    // connections: [["mac", "<mac_str>"]]
    cJSON *connections = cJSON_CreateArray();
    cJSON *mac_pair = cJSON_CreateArray();
    cJSON_AddItemToArray(mac_pair, cJSON_CreateString("mac"));
    cJSON_AddItemToArray(mac_pair, cJSON_CreateString(mac_str));
    cJSON_AddItemToArray(connections, mac_pair);
    cJSON_AddItemToObject(device, "connections", connections);

    char name_buf[48];
    snprintf(name_buf, sizeof(name_buf), DEVICE_NAME " %s", mac_suffix);
    cJSON_AddStringToObject(device, "name", name_buf);
    cJSON_AddStringToObject(device, "model", DEVICE_MODEL);
    cJSON_AddStringToObject(device, "manufacturer", DEVICE_MANUFACTURER);
    cJSON_AddStringToObject(device, "serial_number", serial);
    cJSON_AddStringToObject(device, "sw_version", app->version);
    cJSON_AddStringToObject(device, "hw_version", DEVICE_HW_VERSION);

    char config_url[128];
    snprintf(config_url, sizeof(config_url), "http://%s.local", hostname);
    cJSON_AddStringToObject(device, "configuration_url", config_url);
    cJSON_AddStringToObject(device, "suggested_area", "Pool");

    return device;
}

// Helper function to publish discovery message
static void publish_discovery(const char *component, const char *object_id, const char *config_json)
{
    char device_id[32];
    mqtt_get_device_id(device_id, sizeof(device_id));

    char topic[256];
    snprintf(topic, sizeof(topic), "homeassistant/%s/%s/%s/config", component, device_id, object_id);

    mqtt_publish(topic, config_json, 1, true);
    ESP_LOGI(TAG, "Published discovery: %s/%s", component, object_id);
}

// Retract a discovery message: an empty retained payload on the config topic
// tells HA to delete the entity and clears the broker's retained copy, so it
// doesn't come back on the next HA restart. Harmless if nothing was ever
// published there.
static void remove_discovery(const char *component, const char *object_id)
{
    char device_id[32];
    mqtt_get_device_id(device_id, sizeof(device_id));

    char topic[256];
    snprintf(topic, sizeof(topic), "homeassistant/%s/%s/%s/config", component, device_id, object_id);

    mqtt_publish(topic, "", 1, true);
    ESP_LOGI(TAG, "Removed discovery: %s/%s", component, object_id);
}

// ======================================================
// Entity Builders
// ======================================================
//
// Every entity's config is built the same way: entity_begin() with its display
// name, then the entity's own fields, then entity_finish(), which adds the
// fields every entity shares and publishes it. Its unique_id comes from
// entity_uid().

// Format an entity's unique_id: DISCOVERY_ID_PREFIX, the MAC suffix, then the
// entity's role formatted from `fmt`, e.g. "pool_controller_A1B2C3_valve2"
__attribute__((format(printf, 3, 4)))
static void entity_uid(char *buf, size_t size, const char *fmt, ...)
{
    char mac_suffix[DEVICE_MAC_SUFFIX_LEN];
    device_get_mac_suffix(mac_suffix, sizeof(mac_suffix));

    int n = snprintf(buf, size, DISCOVERY_ID_PREFIX "_%s_", mac_suffix);
    if (n < 0 || (size_t)n >= size) {
        return;
    }
    va_list args;
    va_start(args, fmt);
    vsnprintf(buf + n, size - n, fmt, args);
    va_end(args);
}

// Start an entity's config with its display name
static cJSON *entity_begin(const char *name)
{
    cJSON *root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "name", name);
    return root;
}

// Finish an entity's config and publish it as `component` `uid`: add its
// identity fields (entity_id slug formatted from `slug_fmt`, see
// add_entity_ids), the availability topic and the device block. Frees root.
__attribute__((format(printf, 4, 5)))
static void entity_finish(cJSON *root, const char *component, const char *uid,
                          const char *slug_fmt, ...)
{
    char slug[64];
    va_list args;
    va_start(args, slug_fmt);
    vsnprintf(slug, sizeof(slug), slug_fmt, args);
    va_end(args);

    char device_id[32];
    mqtt_get_device_id(device_id, sizeof(device_id));
    char mac_suffix[DEVICE_MAC_SUFFIX_LEN];
    device_get_mac_suffix(mac_suffix, sizeof(mac_suffix));
    char avail_topic[MQTT_TOPIC_MAX];
    mqtt_topic(avail_topic, sizeof(avail_topic), "availability");

    add_entity_ids(root, component, mac_suffix, uid, slug);
    cJSON_AddStringToObject(root, "availability_topic", avail_topic);
    cJSON_AddItemToObject(root, "device", build_device_cjson(device_id, mac_suffix));

    char *json_str = cJSON_PrintUnformatted(root);
    if (json_str) {
        publish_discovery(component, uid, json_str);
        cJSON_free(json_str);
    } else {
        ESP_LOGE(TAG, "Failed to print discovery JSON for %s", uid);
    }
    cJSON_Delete(root);
}

// ======================================================
// Home Assistant Entity Reset
// ======================================================
//
// Home Assistant assigns an entity_id when it first registers an entity and
// keeps it forever after, so a device whose entities were created under an
// older id scheme never picks up a new one. Clearing the retained discovery
// configs makes HA delete the entities; the fresh configs published on the
// next boot then re-create them under the current scheme (MQTT applies
// `default_entity_id` to an entity restored from a deleted registry entry).
//
// The configs are read back off the broker rather than reconstructed, so
// entities left behind by earlier firmware — published under unique_ids this
// build no longer generates — are cleared too.

#define HA_RESET_TOPIC_FILTER   "homeassistant/+/+/+/config"
#define HA_RESET_COLLECT_MS     3000   // retained configs arrive on subscribe
#define HA_RESET_FLUSH_MS       1000   // let the retractions reach the broker
#define HA_RESET_MAX_TOPICS     128

// Written by the MQTT event handler as configs arrive, read by the reset task
// once it has cleared s_reset_active and no more can be appended.
static atomic_bool s_reset_active = false;
static char *s_reset_topics[HA_RESET_MAX_TOPICS];
static atomic_int s_reset_count = 0;

bool mqtt_discovery_reset_handle_message(const char *topic, int topic_len, int data_len)
{
    if (!atomic_load(&s_reset_active)) {
        return false;
    }

    // Payload continuation of a message whose topic arrived in an earlier
    // event. Swallow it: it belongs to a discovery config, not a command.
    if (topic_len == 0) {
        return true;
    }

    // Only `homeassistant/<component>/<node_id>/<object_id>/config`, and only
    // where <node_id> is ours — everything else on the broker is another
    // device's and must be left alone.
    char buf[256];
    if ((size_t)topic_len >= sizeof(buf)) {
        return false;
    }
    memcpy(buf, topic, topic_len);
    buf[topic_len] = '\0';

    char *segments[5];
    int n_segments = 0;
    for (char *p = buf, *next; n_segments < 5; p = next) {
        segments[n_segments++] = p;
        next = strchr(p, '/');
        if (!next) break;
        *next++ = '\0';
    }
    if (n_segments != 5 || strcmp(segments[0], "homeassistant") != 0 ||
        strcmp(segments[4], "config") != 0) {
        return false;
    }

    char device_id[32];
    mqtt_get_device_id(device_id, sizeof(device_id));
    if (strcmp(segments[2], device_id) != 0) {
        return false;
    }

    // Nothing to clear: an empty payload is a config that has already been
    // retracted, including the echo of our own retraction.
    if (data_len == 0) {
        return true;
    }

    int index = atomic_load(&s_reset_count);
    if (index >= HA_RESET_MAX_TOPICS) {
        ESP_LOGW(TAG, "HA entity reset: topic list full, ignoring %s", buf);
        return true;
    }

    // Restore the separators stripped while splitting.
    for (int i = 1; i < 5; i++) {
        segments[i][-1] = '/';
    }

    // Collect only — the retraction is published from the reset task, because
    // a QoS 1 publish from inside the MQTT event handler deadlocks the client.
    char *copy = strdup(buf);
    if (!copy) {
        ESP_LOGE(TAG, "HA entity reset: out of memory for %s", buf);
        return true;
    }
    // Fill the slot before publishing the new count, so the reset task never
    // sees an index whose topic isn't written yet. Safe with a single writer.
    s_reset_topics[index] = copy;
    atomic_store(&s_reset_count, index + 1);
    return true;
}

static void ha_reset_task(void *arg)
{
    ESP_LOGW(TAG, "HA entity reset: collecting retained discovery configs");
    if (mqtt_subscribe(HA_RESET_TOPIC_FILTER, 1) != ESP_OK) {
        // Nothing was cleared, so there's nothing to republish either: leave
        // the device running rather than rebooting it for no reason.
        atomic_store(&s_reset_active, false);
        ESP_LOGE(TAG, "HA entity reset: could not subscribe, aborted");
        vTaskDelete(NULL);
        return;
    }

    vTaskDelay(pdMS_TO_TICKS(HA_RESET_COLLECT_MS));

    atomic_store(&s_reset_active, false);
    mqtt_unsubscribe(HA_RESET_TOPIC_FILTER);

    int count = atomic_load(&s_reset_count);
    for (int i = 0; i < count; i++) {
        mqtt_publish(s_reset_topics[i], "", 1, true);
        ESP_LOGW(TAG, "HA entity reset: cleared %s", s_reset_topics[i]);
        free(s_reset_topics[i]);
        s_reset_topics[i] = NULL;
    }
    ESP_LOGW(TAG, "HA entity reset: cleared %d discovery topics, restarting", count);

    vTaskDelay(pdMS_TO_TICKS(HA_RESET_FLUSH_MS));
    esp_restart();
}

bool mqtt_discovery_reset_start(void)
{
    if (!mqtt_client_is_connected()) {
        ESP_LOGW(TAG, "HA entity reset needs an MQTT connection");
        return false;
    }

    // Claim the reset here rather than in the task: the web button and the
    // Home Assistant button can both fire before either task has started, and
    // two tasks walking the same topic list would double-free it.
    if (atomic_exchange(&s_reset_active, true)) {
        ESP_LOGW(TAG, "HA entity reset already running");
        return false;
    }
    // Safe to clear only after the claim, and before the task subscribes:
    // nothing can be appended until those retained configs start arriving.
    atomic_store(&s_reset_count, 0);

    if (xTaskCreate(ha_reset_task, "ha_reset", HA_RESET_TASK_STACK, NULL, HA_RESET_TASK_PRIORITY, NULL) != pdPASS) {
        atomic_store(&s_reset_active, false);
        ESP_LOGE(TAG, "HA entity reset: could not start task");
        return false;
    }
    return true;
}

// ======================================================
// Per-Source Temperature Sensor Discovery
// ======================================================

static void publish_temperature_sensor_discovery(
    uint8_t addr_hi, uint8_t addr_lo,
    uint8_t sensor_index, bool single_sensor_source)
{
    char slug[24];
    get_device_slug(addr_hi, addr_lo, slug, sizeof(slug));


    char state_topic[160];
    if (single_sensor_source) {
        mqtt_topic(state_topic, sizeof(state_topic), "temperature/%s/state", slug);
    } else {
        mqtt_topic(state_topic, sizeof(state_topic), "temperature/%s/%u/state", slug, sensor_index);
    }

    char name_buf[16];
    const char *dev_name = get_device_name(addr_hi, addr_lo, name_buf, sizeof(name_buf));

    char display_name[48];
    if (single_sensor_source) {
        snprintf(display_name, sizeof(display_name), "Temp - %s", dev_name);
    } else {
        snprintf(display_name, sizeof(display_name), "Temp %u - %s", sensor_index, dev_name);
    }

    char uid[96];
    char entity_slug[48];
    if (single_sensor_source) {
        entity_uid(uid, sizeof(uid), "temp_%s", slug);
        snprintf(entity_slug, sizeof(entity_slug), "temp_%s", slug);
    } else {
        entity_uid(uid, sizeof(uid), "temp_%s_%u", slug, sensor_index);
        snprintf(entity_slug, sizeof(entity_slug), "temp_%s_%u", slug, sensor_index);
    }

    cJSON *root = entity_begin(display_name);
    cJSON_AddStringToObject(root, "device_class", "temperature");
    cJSON_AddStringToObject(root, "state_class", "measurement");
    cJSON_AddBoolToObject(root, "force_update", true);
    cJSON_AddStringToObject(root, "icon", "mdi:thermometer");
    cJSON_AddStringToObject(root, "state_topic", state_topic);
    cJSON_AddStringToObject(root, "unit_of_measurement", "°C");
    cJSON_AddStringToObject(root, "value_template", "{{ value_json.value }}");
    entity_finish(root, "sensor", uid, "%s", entity_slug);
}

void mqtt_publish_temperature_sensor_discovery_single(
    uint8_t addr_hi, uint8_t addr_lo,
    uint8_t sensor_index, bool single_sensor_source)
{
    ESP_LOGI(TAG, "Publishing temperature sensor discovery for 0x%02X%02X sensor %u",
             addr_hi, addr_lo, sensor_index);
    publish_temperature_sensor_discovery(addr_hi, addr_lo,
                                         sensor_index, single_sensor_source);
}

// ======================================================
// Per-Heater Setpoint Number Discovery
// ======================================================

// Publish one Number entity for a heater's pool or spa setpoint.
static void publish_heater_setpoint_number(int index, bool is_pool)
{
    const char *circuit = is_pool ? "pool" : "spa";
    const char *value_key = is_pool ? "pool_sp" : "spa_sp";

    char state_topic[MQTT_TOPIC_MAX];
    char command_topic[160];
    mqtt_topic(state_topic, sizeof(state_topic), "heater/%d/setpoints/state", index);
    mqtt_topic(command_topic, sizeof(command_topic), "heater/%d/%s_setpoint/set", index, circuit);

    char uid[80];
    entity_uid(uid, sizeof(uid), "heater_%d_%s_setpoint", index, circuit);

    char display_name[40];
    snprintf(display_name, sizeof(display_name), "Heater %d %s Setpoint", index + 1, is_pool ? "Pool" : "Spa");

    char value_template[48];
    snprintf(value_template, sizeof(value_template), "{{ value_json.%s }}", value_key);

    cJSON *root = entity_begin(display_name);
    cJSON_AddStringToObject(root, "device_class", "temperature");
    cJSON_AddStringToObject(root, "icon", "mdi:thermometer");
    cJSON_AddStringToObject(root, "state_topic", state_topic);
    cJSON_AddStringToObject(root, "command_topic", command_topic);
    cJSON_AddStringToObject(root, "unit_of_measurement", "°C");
    cJSON_AddNumberToObject(root, "min", TEMP_SETPOINT_MIN_C);
    cJSON_AddNumberToObject(root, "max", TEMP_SETPOINT_MAX_C);
    cJSON_AddNumberToObject(root, "step", 1);
    cJSON_AddStringToObject(root, "mode", "box");
    cJSON_AddStringToObject(root, "value_template", value_template);
    entity_finish(root, "number", uid, "heater_%d_%s_setpoint", index + 1, circuit);
}

static void remove_heater_spa_setpoint(int index)
{
    char uid[80];
    entity_uid(uid, sizeof(uid), "heater_%d_spa_setpoint", index);
    remove_discovery("number", uid);
}

void mqtt_publish_heater_setpoint_discovery_single(int index, bool include_spa)
{
    if (index < 0 || index >= MAX_HEATERS) return;

    publish_heater_setpoint_number(index, true);   // Pool
    if (include_spa) {
        publish_heater_setpoint_number(index, false);  // Spa
    } else {
        remove_heater_spa_setpoint(index);
    }
}

// ======================================================
// Heater Switch Discovery
// ======================================================

static void publish_heater_discovery(int index)
{
    char state_topic[MQTT_TOPIC_MAX];
    char command_topic[MQTT_TOPIC_MAX];
    mqtt_topic(state_topic, sizeof(state_topic), "heater/%d/state", index);
    mqtt_topic(command_topic, sizeof(command_topic), "heater/%d/set", index);
    char action_topic[MQTT_TOPIC_MAX];
    mqtt_topic(action_topic, sizeof(action_topic), "heater/%d/action/state", index);

    char uid[64];
    entity_uid(uid, sizeof(uid), "heater_%d", index);

    char display_name[32];
    snprintf(display_name, sizeof(display_name), "Heater %d", index + 1);

    cJSON *root = entity_begin(display_name);
    cJSON_AddStringToObject(root, "icon", "mdi:radiator");
    cJSON_AddStringToObject(root, "state_topic", state_topic);
    cJSON_AddStringToObject(root, "command_topic", command_topic);
    cJSON_AddStringToObject(root, "payload_on", "ON");
    cJSON_AddStringToObject(root, "payload_off", "OFF");
    // The Action sensor's "action" (Heating / Idle) as an attribute, so a
    // tile card on the switch can show it, as a channel shows "running".
    // Only a heater that reports it (Connect Inbuilt) publishes this topic.
    cJSON_AddStringToObject(root, "json_attributes_topic", action_topic);
    entity_finish(root, "switch", uid, "heater_%d", index + 1);
}

void mqtt_publish_heater_discovery_single(int index)
{
    ESP_LOGI(TAG, "Publishing discovery for heater %d", index);
    publish_heater_discovery(index);
}

void mqtt_publish_heater_heating_discovery_single(int index)
{
    char state_topic[MQTT_TOPIC_MAX];
    mqtt_topic(state_topic, sizeof(state_topic), "heater/%d/action/state", index);

    char uid[64];
    entity_uid(uid, sizeof(uid), "heater_%d_action", index);

    char display_name[32];
    snprintf(display_name, sizeof(display_name), "Heater %d Action", index + 1);

    // An enum sensor rather than a binary sensor, so it reads Heating / Idle:
    // Home Assistant fixes a binary sensor's state labels by its class
    cJSON *root = entity_begin(display_name);
    cJSON_AddStringToObject(root, "device_class", "enum");
    cJSON_AddStringToObject(root, "icon", "mdi:radiator");
    cJSON_AddStringToObject(root, "state_topic", state_topic);
    cJSON_AddStringToObject(root, "value_template", "{{ value_json.action }}");
    cJSON *options = cJSON_CreateArray();
    cJSON_AddItemToArray(options, cJSON_CreateString(HEATER_ACTION_HEATING));
    cJSON_AddItemToArray(options, cJSON_CreateString(HEATER_ACTION_IDLE));
    cJSON_AddItemToObject(root, "options", options);
    entity_finish(root, "sensor", uid, "heater_%d_action", index + 1);
}

// ======================================================
// Gas Heater Detail Discovery
// ======================================================

static void publish_gas_heater_detail_discovery(int index)
{
    char state_topic[MQTT_TOPIC_MAX];
    mqtt_topic(state_topic, sizeof(state_topic), "heater/%d/gas_status/state", index);

    char display_name[48];
    char uid[72];

    // Status sensor — the gas_heater_status_t string (off/heating/igniting/…)
    snprintf(display_name, sizeof(display_name), "Heater %d Status", index + 1);
    entity_uid(uid, sizeof(uid), "heater_%d_gas_status", index);
    {
        cJSON *root = entity_begin(display_name);
        cJSON_AddStringToObject(root, "device_class", "enum");
        cJSON_AddStringToObject(root, "icon", "mdi:thermometer-lines");
        cJSON_AddStringToObject(root, "state_topic", state_topic);
        cJSON_AddStringToObject(root, "value_template", "{{ value_json.status }}");
        cJSON *status_opts = cJSON_CreateArray();
        for (int i = 0; i < HEATER_STATUS_NAME_COUNT; i++) {
            cJSON_AddItemToArray(status_opts, cJSON_CreateString(HEATER_STATUS_NAMES[i]));
        }
        cJSON_AddItemToObject(root, "options", status_opts);
        entity_finish(root, "sensor", uid, "heater_%d_status", index + 1);
    }

    // Water flow binary sensor
    snprintf(display_name, sizeof(display_name), "Heater %d Water Flow", index + 1);
    entity_uid(uid, sizeof(uid), "heater_%d_water_flow", index);
    {
        cJSON *root = entity_begin(display_name);
        cJSON_AddStringToObject(root, "device_class", "running");
        cJSON_AddStringToObject(root, "state_topic", state_topic);
        cJSON_AddStringToObject(root, "value_template", "{{ 'ON' if value_json.water_flow else 'OFF' }}");
        entity_finish(root, "binary_sensor", uid, "heater_%d_water_flow", index + 1);
    }

    // Locked out binary sensor
    snprintf(display_name, sizeof(display_name), "Heater %d Locked Out", index + 1);
    entity_uid(uid, sizeof(uid), "heater_%d_locked_out", index);
    {
        cJSON *root = entity_begin(display_name);
        cJSON_AddStringToObject(root, "state_topic", state_topic);
        cJSON_AddStringToObject(root, "value_template", "{{ 'ON' if value_json.locked_out else 'OFF' }}");
        entity_finish(root, "binary_sensor", uid, "heater_%d_locked_out", index + 1);
    }

    // Burner state sensor (off/igniting/alight)
    snprintf(display_name, sizeof(display_name), "Heater %d Burner", index + 1);
    entity_uid(uid, sizeof(uid), "heater_%d_burner", index);
    {
        cJSON *root = entity_begin(display_name);
        cJSON_AddStringToObject(root, "device_class", "enum");
        cJSON_AddStringToObject(root, "icon", "mdi:fire");
        cJSON_AddStringToObject(root, "state_topic", state_topic);
        cJSON_AddStringToObject(root, "value_template", "{{ value_json.burner }}");
        cJSON *burner_opts = cJSON_CreateArray();
        for (int i = 0; i < BURNER_STATE_NAME_COUNT; i++) {
            cJSON_AddItemToArray(burner_opts, cJSON_CreateString(BURNER_STATE_NAMES[i]));
        }
        cJSON_AddItemToObject(root, "options", burner_opts);
        entity_finish(root, "sensor", uid, "heater_%d_burner", index + 1);
    }

    // General service required binary sensor
    snprintf(display_name, sizeof(display_name), "Heater %d General Service Required", index + 1);
    entity_uid(uid, sizeof(uid), "heater_%d_general_service", index);
    {
        cJSON *root = entity_begin(display_name);
        cJSON_AddStringToObject(root, "device_class", "problem");
        cJSON_AddStringToObject(root, "icon", "mdi:wrench-alert");
        cJSON_AddStringToObject(root, "state_topic", state_topic);
        cJSON_AddStringToObject(root, "value_template", "{{ 'ON' if value_json.general_service_required else 'OFF' }}");
        entity_finish(root, "binary_sensor", uid, "heater_%d_general_service", index + 1);
    }

    // Ignition service required binary sensor
    snprintf(display_name, sizeof(display_name), "Heater %d Ignition Service Required", index + 1);
    entity_uid(uid, sizeof(uid), "heater_%d_ignition_service", index);
    {
        cJSON *root = entity_begin(display_name);
        cJSON_AddStringToObject(root, "device_class", "problem");
        cJSON_AddStringToObject(root, "icon", "mdi:fire-alert");
        cJSON_AddStringToObject(root, "state_topic", state_topic);
        cJSON_AddStringToObject(root, "value_template", "{{ 'ON' if value_json.ignition_service_required else 'OFF' }}");
        entity_finish(root, "binary_sensor", uid, "heater_%d_ignition_service", index + 1);
    }

    // Cooling available binary sensor
    snprintf(display_name, sizeof(display_name), "Heater %d Cooling Available", index + 1);
    entity_uid(uid, sizeof(uid), "heater_%d_cooling_available", index);
    {
        cJSON *root = entity_begin(display_name);
        cJSON_AddStringToObject(root, "icon", "mdi:snowflake");
        cJSON_AddStringToObject(root, "state_topic", state_topic);
        cJSON_AddStringToObject(root, "value_template", "{{ 'ON' if value_json.cooling_available else 'OFF' }}");
        entity_finish(root, "binary_sensor", uid, "heater_%d_cooling_available", index + 1);
    }
}

void mqtt_publish_gas_heater_discovery_single(int index)
{
    ESP_LOGI(TAG, "Publishing gas heater detail discovery for heater %d", index);
    publish_gas_heater_detail_discovery(index);
}

// Retract every entity a heater slot can have (switch, setpoint numbers and
// the gas heater detail sensors), for a heater that isn't configured.
void mqtt_remove_heater_discovery(int index)
{
    if (index < 0 || index >= MAX_HEATERS) return;

    static const struct {
        const char *component;
        const char *suffix;   // appended to "<prefix>_<mac>_heater_<index>"
    } HEATER_ENTITIES[] = {
        {"switch",        ""},
        {"sensor",        "_action"},
        {"number",        "_pool_setpoint"},
        {"number",        "_spa_setpoint"},
        {"sensor",        "_gas_status"},
        {"binary_sensor", "_water_flow"},
        {"binary_sensor", "_locked_out"},
        {"sensor",        "_burner"},
        {"binary_sensor", "_general_service"},
        {"binary_sensor", "_ignition_service"},
        {"binary_sensor", "_cooling_available"},
    };

    ESP_LOGI(TAG, "Removing discovery for unconfigured heater %d", index);
    for (size_t i = 0; i < sizeof(HEATER_ENTITIES) / sizeof(HEATER_ENTITIES[0]); i++) {
        char uid[80];
        entity_uid(uid, sizeof(uid), "heater_%d%s", index, HEATER_ENTITIES[i].suffix);
        remove_discovery(HEATER_ENTITIES[i].component, uid);
    }
}

// ======================================================
// Mode Select Discovery
// ======================================================

static void publish_mode_discovery(void)
{
    char state_topic[MQTT_TOPIC_MAX];
    char command_topic[MQTT_TOPIC_MAX];
    mqtt_topic(state_topic, sizeof(state_topic), "mode/state");
    mqtt_topic(command_topic, sizeof(command_topic), "mode/set");

    char uid[64];
    entity_uid(uid, sizeof(uid), "mode");

    cJSON *root = entity_begin("Mode");
    cJSON_AddStringToObject(root, "state_topic", state_topic);
    cJSON_AddStringToObject(root, "command_topic", command_topic);

    cJSON *opts = cJSON_CreateArray();
    cJSON_AddItemToArray(opts, cJSON_CreateString("Pool"));
    cJSON_AddItemToArray(opts, cJSON_CreateString("Spa"));
    cJSON_AddItemToObject(root, "options", opts);

    entity_finish(root, "select", uid, "mode");
}

void mqtt_remove_mode_discovery(void)
{
    char uid[64];
    entity_uid(uid, sizeof(uid), "mode");

    ESP_LOGI(TAG, "Removing mode select discovery: separate pool and spa modes are off");
    remove_discovery("select", uid);
}

// ======================================================
// Channel Switch Discovery (8 channels)
// ======================================================

static void publish_channel_discovery(int channel_num, const char *channel_name,
                                      bool include_state_entities, bool include_power_sensors,
                                      bool include_pump_mode_select, bool multi_speed_pump,
                                      const char *icon)
{
    char state_topic[MQTT_TOPIC_MAX];
    char command_topic[MQTT_TOPIC_MAX];
    mqtt_topic(state_topic, sizeof(state_topic), "channel/%d/state", channel_num);
    mqtt_topic(command_topic, sizeof(command_topic), "channel/%d/set", channel_num);

    // Display name only — unique IDs below are keyed on the stable channel
    // number alone, never on the name. The name can legitimately change
    // between discovery publishes (e.g. it's empty until the bus's channel-
    // name broadcast arrives, so an early publish falls back to the type
    // name); if that mutable value were embedded in the unique_id, each
    // change would register as a brand-new HA entity while the old one
    // lingers as an orphaned duplicate (retained on the broker forever).
    char display_name[64];
    if (channel_name && channel_name[0] != '\0') {
        snprintf(display_name, sizeof(display_name), "%s", channel_name);
    } else {
        snprintf(display_name, sizeof(display_name), "Channel %d", channel_num);
    }

    // Build unique IDs
    char sensor_uid[64];
    char button_uid[64];
    char active_uid[64];
    entity_uid(sensor_uid, sizeof(sensor_uid), "ch%d", channel_num);
    entity_uid(button_uid, sizeof(button_uid), "ch%d_toggle", channel_num);
    entity_uid(active_uid, sizeof(active_uid), "ch%d_active", channel_num);

    if (include_state_entities) {
        // Sensor for state
        {
            cJSON *root = entity_begin(display_name);
            cJSON_AddStringToObject(root, "state_topic", state_topic);
            cJSON_AddStringToObject(root, "value_template", "{{ value_json.state }}");
            // Expose the rest of the state JSON (active, power) as attributes,
            // so a card on this entity can show them next to the state
            cJSON_AddStringToObject(root, "json_attributes_topic", state_topic);
            if (icon) cJSON_AddStringToObject(root, "icon", icon);
            entity_finish(root, "sensor", sensor_uid, "channel_%d", channel_num);
        }

        // Button for toggle
        {
            cJSON *root = entity_begin(display_name);
            cJSON_AddStringToObject(root, "command_topic", command_topic);
            cJSON_AddStringToObject(root, "payload_press", "TOGGLE");
            if (icon) cJSON_AddStringToObject(root, "icon", icon);
            entity_finish(root, "button", button_uid, "channel_%d_toggle", channel_num);
        }

        // Binary sensor for active state
        {
            char active_name[80];
            snprintf(active_name, sizeof(active_name), "%s Active", display_name);

            cJSON *root = entity_begin(active_name);
            cJSON_AddStringToObject(root, "state_topic", state_topic);
            cJSON_AddStringToObject(root, "value_template", "{{ 'ON' if value_json.active else 'OFF' }}");
            // Shows as Running / Not running, and highlights while running
            cJSON_AddStringToObject(root, "device_class", "running");
            if (icon) cJSON_AddStringToObject(root, "icon", icon);
            entity_finish(root, "binary_sensor", active_uid, "channel_%d_active", channel_num);
        }
    }

    // Number for the configured power estimate (Watts). 0 = unset, which
    // leaves the channel with nothing to report (see channel_power_get_effective).
    {
        char power_command_topic[MQTT_TOPIC_MAX];
        mqtt_topic(power_command_topic, sizeof(power_command_topic),
                 "channel/%d/power/set", channel_num);

        char power_uid[80];
        entity_uid(power_uid, sizeof(power_uid), "ch%d_config_power", channel_num);

        char power_name[96];
        snprintf(power_name, sizeof(power_name), "Power: %s", display_name);

        cJSON *root = entity_begin(power_name);
        cJSON_AddStringToObject(root, "icon", "mdi:flash-outline");
        cJSON_AddStringToObject(root, "state_topic", state_topic);
        cJSON_AddStringToObject(root, "command_topic", power_command_topic);
        cJSON_AddStringToObject(root, "value_template", "{{ value_json.configured_watts }}");
        cJSON_AddStringToObject(root, "unit_of_measurement", "W");
        cJSON_AddNumberToObject(root, "min", 0);
        cJSON_AddNumberToObject(root, "max", 10000);
        cJSON_AddNumberToObject(root, "step", 1);
        cJSON_AddStringToObject(root, "mode", "box");
        cJSON_AddStringToObject(root, "entity_category", "config");
        entity_finish(root, "number", power_uid, "channel_%d_configured_power", channel_num);
    }

    // Pump mode select — a direct state set via CMD 0x0F, as opposed to the
    // toggle button above, which can only advance the channel one step around
    // a fixed ring. Supplements that button rather than replacing it.
    //
    // The option list depends on whether this channel drives a multi-speed
    // pump, which the bus never states outright (see filter_pump_type.h); the
    // caller works that out. Until it is known we offer Off/Auto/On: "On" is
    // valid either way, and it is also what resolves the question — a
    // multi-speed channel answers it by
    // reporting a named speed, a single-speed one by reporting On. This entity is
    // deliberately not optimistic: the selection only sticks once the
    // Touchscreen's own 0x0B broadcast confirms it, so a command the
    // Touchscreen ignores visibly snaps back.
    char mode_uid[64];
    entity_uid(mode_uid, sizeof(mode_uid), "ch%d_mode", channel_num);

    if (include_pump_mode_select) {
        char mode_command_topic[MQTT_TOPIC_MAX];
        mqtt_topic(mode_command_topic, sizeof(mode_command_topic),
                 "channel/%d/mode/set", channel_num);

        char mode_name[80];
        snprintf(mode_name, sizeof(mode_name), "%s Mode", display_name);

        cJSON *root = entity_begin(mode_name);
        cJSON_AddStringToObject(root, "state_topic", state_topic);
        cJSON_AddStringToObject(root, "command_topic", mode_command_topic);

        // Option strings are CHANNEL_STATE_NAMES verbatim. The channel's state
        // topic publishes from the same table (mqtt_publish_channel) and the
        // command handler parses against it, so an option always matches the
        // state HA reads back.
        cJSON *opts = cJSON_CreateArray();
        cJSON_AddItemToArray(opts, cJSON_CreateString(CHANNEL_STATE_NAMES[0]));  // Off
        cJSON_AddItemToArray(opts, cJSON_CreateString(CHANNEL_STATE_NAMES[1]));  // Auto
        if (multi_speed_pump) {
            // "On" is omitted deliberately: the Touchscreen normalises it to
            // High Speed on these channels and never reports it back, so it
            // would be an option that silently means something else.
            for (int i = 3; i < CHANNEL_STATE_COUNT; i++) {  // Low / Medium / High
                cJSON_AddItemToArray(opts, cJSON_CreateString(CHANNEL_STATE_NAMES[i]));
            }
        } else {
            cJSON_AddItemToArray(opts, cJSON_CreateString(CHANNEL_STATE_NAMES[2]));  // On
        }
        cJSON_AddItemToObject(root, "options", opts);

        cJSON_AddStringToObject(root, "value_template", "{{ value_json.state }}");
        cJSON_AddStringToObject(root, "json_attributes_topic", state_topic);
        if (icon) cJSON_AddStringToObject(root, "icon", icon);
        entity_finish(root, "select", mode_uid, "channel_%d_mode", channel_num);
    } else {
        // Retract it if this channel is no longer pump-driven, so a re-typed
        // channel doesn't leave an orphan select retained on the broker.
        remove_discovery("select", mode_uid);
    }

    // Power and energy sensors, only once the channel actually has a
    // configured wattage to work from. Without one they
    // could never report anything but unknown, so publishing them on a stock
    // install would just litter HA with dead entities. mqtt_publish_channel
    // re-runs discovery when the source appears or goes away, and the retract
    // below also cleans up entities left by earlier firmware that published
    // these unconditionally.
    if (!include_power_sensors) {
        char uid[80];
        entity_uid(uid, sizeof(uid), "ch%d_power_sensor", channel_num);
        remove_discovery("sensor", uid);
        entity_uid(uid, sizeof(uid), "ch%d_energy", channel_num);
        remove_discovery("sensor", uid);
        return;
    }

    // Sensor for live power: the configured estimate, gated by active state.
    {
        char power_sensor_uid[80];
        entity_uid(power_sensor_uid, sizeof(power_sensor_uid), "ch%d_power_sensor", channel_num);

        char power_sensor_name[80];
        snprintf(power_sensor_name, sizeof(power_sensor_name), "%s Power", display_name);

        cJSON *root = entity_begin(power_sensor_name);
        cJSON_AddStringToObject(root, "device_class", "power");
        cJSON_AddStringToObject(root, "state_class", "measurement");
        cJSON_AddStringToObject(root, "unit_of_measurement", "W");
        cJSON_AddStringToObject(root, "state_topic", state_topic);
        cJSON_AddStringToObject(root, "value_template", "{{ value_json.power_watts }}");
        entity_finish(root, "sensor", power_sensor_uid, "channel_%d_power", channel_num);
    }

    // Energy sensor: cumulative kWh, integrated on-device from the effective
    // power over time (see channel_energy.c). The accumulator lives in RAM
    // only and resets to 0 on reboot; state_class total_increasing tells HA
    // to treat a value drop as a meter reset rather than corrupt long-term
    // statistics, so this is safe without NVS persistence.
    {
        char energy_state_topic[MQTT_TOPIC_MAX];
        mqtt_topic(energy_state_topic, sizeof(energy_state_topic),
                 "channel/%d/energy/state", channel_num);

        char energy_uid[80];
        entity_uid(energy_uid, sizeof(energy_uid), "ch%d_energy", channel_num);

        char energy_name[96];
        snprintf(energy_name, sizeof(energy_name), "%s Energy", display_name);

        cJSON *root = entity_begin(energy_name);
        cJSON_AddStringToObject(root, "device_class", "energy");
        cJSON_AddStringToObject(root, "state_class", "total_increasing");
        cJSON_AddStringToObject(root, "unit_of_measurement", "kWh");
        cJSON_AddStringToObject(root, "state_topic", energy_state_topic);
        cJSON_AddStringToObject(root, "value_template", "{{ value_json.energy_kwh }}");
        entity_finish(root, "sensor", energy_uid, "channel_%d_energy", channel_num);
    }
}

// ======================================================
// System Baseline Power Discovery
// ======================================================

// The always-on draw that isn't attributable to any one channel — the
// controller itself, chlorinator standby, and so on. Mirrors a channel's
// power trio (configurable wattage, live power, cumulative energy) but has
// no active state: a configured baseline is always drawing, so its power
// sensor simply reports the configured figure.
static void publish_system_power_discovery(bool include_power_sensors)
{
    char state_topic[MQTT_TOPIC_MAX];
    mqtt_topic(state_topic, sizeof(state_topic), "system/power/state");

    // Number for the configured baseline (Watts). Always published — it's how
    // the baseline gets set in the first place, so gating it would leave no
    // way to turn the sensors below on.
    {
        char command_topic[MQTT_TOPIC_MAX];
        mqtt_topic(command_topic, sizeof(command_topic), "system/power/set");

        char uid[80];
        entity_uid(uid, sizeof(uid), "system_config_power");

        cJSON *root = entity_begin("Power: System");
        cJSON_AddStringToObject(root, "icon", "mdi:flash-outline");
        cJSON_AddStringToObject(root, "state_topic", state_topic);
        cJSON_AddStringToObject(root, "command_topic", command_topic);
        cJSON_AddStringToObject(root, "value_template", "{{ value_json.configured_watts }}");
        cJSON_AddStringToObject(root, "unit_of_measurement", "W");
        cJSON_AddNumberToObject(root, "min", 0);
        cJSON_AddNumberToObject(root, "max", 10000);
        cJSON_AddNumberToObject(root, "step", 1);
        cJSON_AddStringToObject(root, "mode", "box");
        cJSON_AddStringToObject(root, "entity_category", "config");
        entity_finish(root, "number", uid, "system_configured_power");
    }

    // Power and energy sensors, only once a baseline is actually configured —
    // same reasoning as the per-channel pair (see publish_channel_discovery).
    if (!include_power_sensors) {
        char uid[80];
        entity_uid(uid, sizeof(uid), "system_power_sensor");
        remove_discovery("sensor", uid);
        entity_uid(uid, sizeof(uid), "system_energy");
        remove_discovery("sensor", uid);
        return;
    }

    {
        char uid[80];
        entity_uid(uid, sizeof(uid), "system_power_sensor");

        cJSON *root = entity_begin("System Power");
        cJSON_AddStringToObject(root, "device_class", "power");
        cJSON_AddStringToObject(root, "state_class", "measurement");
        cJSON_AddStringToObject(root, "unit_of_measurement", "W");
        cJSON_AddStringToObject(root, "state_topic", state_topic);
        cJSON_AddStringToObject(root, "value_template", "{{ value_json.power_watts }}");
        entity_finish(root, "sensor", uid, "system_power");
    }

    {
        char energy_state_topic[MQTT_TOPIC_MAX];
        mqtt_topic(energy_state_topic, sizeof(energy_state_topic),
                 "system/energy/state");

        char uid[80];
        entity_uid(uid, sizeof(uid), "system_energy");

        cJSON *root = entity_begin("System Energy");
        cJSON_AddStringToObject(root, "device_class", "energy");
        cJSON_AddStringToObject(root, "state_class", "total_increasing");
        cJSON_AddStringToObject(root, "unit_of_measurement", "kWh");
        cJSON_AddStringToObject(root, "state_topic", energy_state_topic);
        cJSON_AddStringToObject(root, "value_template", "{{ value_json.energy_kwh }}");
        entity_finish(root, "sensor", uid, "system_energy");
    }
}

// ======================================================
// Light Discovery (4 zones)
// ======================================================

static void publish_light_discovery(int zone_num, const char *zone_name,
                                     uint8_t multicolor_light_type)
{
    char state_topic[MQTT_TOPIC_MAX];
    char command_topic[MQTT_TOPIC_MAX];
    mqtt_topic(state_topic, sizeof(state_topic), "light/%d/state", zone_num);
    mqtt_topic(command_topic, sizeof(command_topic), "light/%d/set", zone_num);

    char uid[64];
    entity_uid(uid, sizeof(uid), "light%d", zone_num);

    char display_name[48];
    if (zone_name && zone_name[0] != '\0') {
        snprintf(display_name, sizeof(display_name), "%s", zone_name);
    } else {
        snprintf(display_name, sizeof(display_name), "Light Zone %d", zone_num);
    }

    cJSON *root = entity_begin(display_name);
    cJSON_AddStringToObject(root, "state_topic", state_topic);
    cJSON_AddStringToObject(root, "command_topic", command_topic);
    cJSON_AddStringToObject(root, "payload_on", "ON");
    cJSON_AddStringToObject(root, "payload_off", "OFF");
    cJSON_AddStringToObject(root, "state_value_template",
                            "{% if value_json.state == 'On' %}ON{% else %}OFF{% endif %}");

    // Color selection as an effect list for multicolor zones: the model's
    // subset of the shared color table (register 0xF0 selects the model)
    int color_count = 0;
    const uint8_t *color_codes = multicolor_light_color_codes(multicolor_light_type, &color_count);
    if (color_codes && color_count > 0) {
        char effect_command_topic[MQTT_TOPIC_MAX];
        mqtt_topic(effect_command_topic, sizeof(effect_command_topic),
                 "light/%d/color/set", zone_num);

        cJSON *effect_list = cJSON_CreateArray();
        for (int i = 0; i < color_count; i++) {
            if (color_codes[i] < LIGHTING_COLOR_COUNT) {
                cJSON_AddItemToArray(effect_list, cJSON_CreateString(LIGHTING_COLOR_NAMES[color_codes[i]]));
            }
        }
        cJSON_AddItemToObject(root, "effect_list", effect_list);
        cJSON_AddStringToObject(root, "effect_command_topic", effect_command_topic);
        cJSON_AddStringToObject(root, "effect_state_topic", state_topic);
        cJSON_AddStringToObject(root, "effect_value_template", "{{ value_json.color }}");
    }

    entity_finish(root, "light", uid, "light_%d", zone_num);

    // Resync button for multicolor zones: pressing it fires the Light Resync
    // Command (CMD 0x3C) for this zone
    char resync_uid[64];
    entity_uid(resync_uid, sizeof(resync_uid), "light%d_resync", zone_num);

    if (color_codes && color_count > 0) {
        char resync_command_topic[MQTT_TOPIC_MAX];
        mqtt_topic(resync_command_topic, sizeof(resync_command_topic),
                 "light/%d/resync", zone_num);

        char resync_name[64];
        snprintf(resync_name, sizeof(resync_name), "%s Resync", display_name);

        cJSON *btn = entity_begin(resync_name);
        cJSON_AddStringToObject(btn, "command_topic", resync_command_topic);
        cJSON_AddStringToObject(btn, "icon", "mdi:sync");
        entity_finish(btn, "button", resync_uid, "light_%d_resync", zone_num);
    } else {
        // Clear any previously published resync button if the zone is no
        // longer multicolor
        remove_discovery("button", resync_uid);
    }
}

// ======================================================
// pH Sensor Discovery
// ======================================================

static void publish_ph_discovery(void)
{
    char state_topic[MQTT_TOPIC_MAX];
    mqtt_topic(state_topic, sizeof(state_topic), "chlorinator/state");

    char uid[64];
    entity_uid(uid, sizeof(uid), "ph");

    cJSON *root = entity_begin("pH");
    cJSON_AddStringToObject(root, "state_topic", state_topic);
    // pH is dimensionless: HA's `ph` device class accepts no unit at all
    // (DEVICE_CLASS_UNITS maps it to {None}), so adding one costs the class.
    cJSON_AddStringToObject(root, "device_class", "ph");
    cJSON_AddStringToObject(root, "state_class", "measurement");
    cJSON_AddStringToObject(root, "value_template", "{{ value_json.ph }}");
    entity_finish(root, "sensor", uid, "ph");
}

// ======================================================
// ORP Sensor Discovery
// ======================================================

static void publish_orp_discovery(void)
{
    char state_topic[MQTT_TOPIC_MAX];
    mqtt_topic(state_topic, sizeof(state_topic), "chlorinator/state");

    char uid[64];
    entity_uid(uid, sizeof(uid), "orp");

    cJSON *root = entity_begin("ORP");
    cJSON_AddStringToObject(root, "device_class", "voltage");
    cJSON_AddStringToObject(root, "state_topic", state_topic);
    cJSON_AddStringToObject(root, "state_class", "measurement");
    cJSON_AddStringToObject(root, "value_template", "{{ value_json.orp }}");
    cJSON_AddStringToObject(root, "unit_of_measurement", "mV");
    entity_finish(root, "sensor", uid, "orp");
}

// ======================================================
// pH Setpoint Number Discovery
// ======================================================

// The state comes from the chlorinator's CMD 0x1D, not from the command, so
// after a change the entity shows the new value once the next ~60 s cycle
// confirms it.
static void publish_ph_setpoint_discovery(void)
{
    char state_topic[MQTT_TOPIC_MAX];
    char command_topic[MQTT_TOPIC_MAX];
    mqtt_topic(state_topic, sizeof(state_topic), "chlorinator/state");
    mqtt_topic(command_topic, sizeof(command_topic), "chlorinator/ph_setpoint/set");

    char uid[64];
    entity_uid(uid, sizeof(uid), "ph_setpoint");

    // Earlier firmware published the setpoint as a read-only sensor.
    remove_discovery("sensor", uid);

    cJSON *root = entity_begin("pH Setpoint");
    cJSON_AddStringToObject(root, "state_topic", state_topic);
    cJSON_AddStringToObject(root, "command_topic", command_topic);
    cJSON_AddStringToObject(root, "value_template", "{{ value_json.ph_setpoint }}");
    cJSON_AddStringToObject(root, "device_class", "ph");
    cJSON_AddStringToObject(root, "icon", "mdi:ph");
    cJSON_AddNumberToObject(root, "min", CHLOR_PH_SETPOINT_MIN);
    cJSON_AddNumberToObject(root, "max", CHLOR_PH_SETPOINT_MAX);
    cJSON_AddNumberToObject(root, "step", 1.0 / CHLOR_PH_SCALE);
    cJSON_AddStringToObject(root, "mode", "box");
    entity_finish(root, "number", uid, "ph_setpoint");
}

// ======================================================
// ORP Setpoint Number Discovery
// ======================================================

// Confirmed by the chlorinator's CMD 0x1D, as for the pH setpoint above.
static void publish_orp_setpoint_discovery(void)
{
    char state_topic[MQTT_TOPIC_MAX];
    char command_topic[MQTT_TOPIC_MAX];
    mqtt_topic(state_topic, sizeof(state_topic), "chlorinator/state");
    mqtt_topic(command_topic, sizeof(command_topic), "chlorinator/orp_setpoint/set");

    char uid[64];
    entity_uid(uid, sizeof(uid), "orp_setpoint");

    // Earlier firmware published the setpoint as a read-only sensor.
    remove_discovery("sensor", uid);

    cJSON *root = entity_begin("ORP Setpoint");
    cJSON_AddStringToObject(root, "device_class", "voltage");
    cJSON_AddStringToObject(root, "state_topic", state_topic);
    cJSON_AddStringToObject(root, "command_topic", command_topic);
    cJSON_AddStringToObject(root, "value_template", "{{ value_json.orp_setpoint }}");
    cJSON_AddStringToObject(root, "unit_of_measurement", "mV");
    cJSON_AddNumberToObject(root, "min", CHLOR_ORP_SETPOINT_MIN_MV);
    cJSON_AddNumberToObject(root, "max", CHLOR_ORP_SETPOINT_MAX_MV);
    cJSON_AddNumberToObject(root, "step", CHLOR_ORP_SETPOINT_STEP_MV);
    cJSON_AddStringToObject(root, "mode", "box");
    entity_finish(root, "number", uid, "orp_setpoint");
}

// ======================================================
// Chlorinator Statistics Sensor Discovery
// ======================================================

// One entry per chlor_stat_t, in enum order. key is both the chlorinator
// state JSON field and the entity's object_id suffix. NULL fields are omitted.
// pH has no unit: HA's `ph` device class accepts none (see publish_ph_discovery).
static const struct {
    const char *key;
    const char *name;
    const char *device_class;
    const char *unit;
    const char *state_class;
    const char *icon;
} CHLOR_STAT_SENSORS[CHLOR_STAT_COUNT] = {
    [CHLOR_STAT_CELL_RUNNING_TIME]     = {"cell_running_time",          "Cell Running Time",          "duration", "h",  "total_increasing", NULL},
    [CHLOR_STAT_LOW_SALT_RUNNING_TIME] = {"low_salt_cell_running_time", "Low Salt Cell Running Time", "duration", "h",  "total_increasing", NULL},
    [CHLOR_STAT_LOWEST_PH]             = {"ph_lowest",                  "Lowest pH Measured",         "ph",       NULL, NULL,               NULL},
    [CHLOR_STAT_HIGHEST_PH]            = {"ph_highest",                 "Highest pH Measured",        "ph",       NULL, NULL,               NULL},
    [CHLOR_STAT_LOWEST_ORP]            = {"orp_lowest",                 "Lowest ORP Measured",        "voltage",  "mV", NULL,               NULL},
    [CHLOR_STAT_HIGHEST_ORP]           = {"orp_highest",                "Highest ORP Measured",       "voltage",  "mV", NULL,               NULL},
    [CHLOR_STAT_PREV_DAY_CELL_LOAD]    = {"previous_day_cell_load",     "Previous Day Cell Load",     NULL,       "%",  "measurement",      "mdi:chart-bar"},
};

const char *mqtt_chlor_stat_key(chlor_stat_t stat)
{
    return CHLOR_STAT_SENSORS[stat].key;
}

void mqtt_publish_chlor_stat_discovery_single(chlor_stat_t stat)
{
    const char *key = CHLOR_STAT_SENSORS[stat].key;

    char state_topic[MQTT_TOPIC_MAX];
    mqtt_topic(state_topic, sizeof(state_topic), "chlorinator/state");

    char uid[64];
    entity_uid(uid, sizeof(uid), "%s", key);

    char value_template[64];
    snprintf(value_template, sizeof(value_template), "{{ value_json.%s }}", key);

    cJSON *root = entity_begin(CHLOR_STAT_SENSORS[stat].name);
    cJSON_AddStringToObject(root, "state_topic", state_topic);
    cJSON_AddStringToObject(root, "value_template", value_template);
    if (CHLOR_STAT_SENSORS[stat].device_class) {
        cJSON_AddStringToObject(root, "device_class", CHLOR_STAT_SENSORS[stat].device_class);
    }
    if (CHLOR_STAT_SENSORS[stat].unit) {
        cJSON_AddStringToObject(root, "unit_of_measurement", CHLOR_STAT_SENSORS[stat].unit);
    }
    if (CHLOR_STAT_SENSORS[stat].state_class) {
        cJSON_AddStringToObject(root, "state_class", CHLOR_STAT_SENSORS[stat].state_class);
    }
    if (CHLOR_STAT_SENSORS[stat].icon) {
        cJSON_AddStringToObject(root, "icon", CHLOR_STAT_SENSORS[stat].icon);
    }
    entity_finish(root, "sensor", uid, "%s", key);
}

// ======================================================
// Chlorine Output Level Sensor Discovery
// ======================================================

static void publish_chlor_output_level_discovery(void)
{
    char state_topic[MQTT_TOPIC_MAX];
    mqtt_topic(state_topic, sizeof(state_topic), "chlorinator/state");

    char uid[64];
    entity_uid(uid, sizeof(uid), "chlor_output_level");

    cJSON *root = entity_begin("Chlorine Output Level");
    cJSON_AddStringToObject(root, "state_topic", state_topic);
    cJSON_AddStringToObject(root, "value_template", "{{ value_json.chlor_output_level }}");
    cJSON_AddStringToObject(root, "icon", "mdi:gauge");
    entity_finish(root, "sensor", uid, "chlor_output_level");
}

// ======================================================
// Pump Sensor Discovery (speed, power, energy)
// ======================================================

static void publish_pump_discovery(bool include_power_sensors)
{
    char state_topic[MQTT_TOPIC_MAX];
    mqtt_topic(state_topic, sizeof(state_topic), "pump/state");

    char uid[64];
    entity_uid(uid, sizeof(uid), "pump_speed");

    cJSON *root = entity_begin("Pump Speed");
    cJSON_AddStringToObject(root, "state_class", "measurement");
    cJSON_AddBoolToObject(root, "force_update", true);
    cJSON_AddStringToObject(root, "state_topic", state_topic);
    cJSON_AddStringToObject(root, "value_template", "{{ value_json.speed_rpm }}");
    cJSON_AddStringToObject(root, "unit_of_measurement", "RPM");
    cJSON_AddStringToObject(root, "icon", "mdi:pump");
    entity_finish(root, "sensor", uid, "pump_speed");

    // Power and energy sensors, only once the pump has actually broadcast a
    // wattage — it also sends speed-only telemetry (CMD 0x3B with a 2-byte
    // payload), and a pump that only ever does that would leave both entities
    // sitting at unknown. Same reasoning as the per-channel pair (see
    // publish_channel_discovery), including the retraction that cleans them up
    // if the source never appears.
    char power_uid[64];
    char energy_uid[64];
    entity_uid(power_uid, sizeof(power_uid), "pump_power");
    entity_uid(energy_uid, sizeof(energy_uid), "pump_energy");

    if (!include_power_sensors) {
        remove_discovery("sensor", power_uid);
        remove_discovery("sensor", energy_uid);
        return;
    }

    // The pump's own metered draw, reported independently of the Filter
    // channel that switches it. The channel's configured estimate covers
    // whatever else is wired to that channel (a chlorinator, say) and never
    // includes these watts, so the two don't overlap.
    {
        cJSON *power_root = entity_begin("Pump Power");
        cJSON_AddStringToObject(power_root, "device_class", "power");
        cJSON_AddStringToObject(power_root, "state_class", "measurement");
        cJSON_AddStringToObject(power_root, "state_topic", state_topic);
        cJSON_AddStringToObject(power_root, "value_template", "{{ value_json.power_watts }}");
        cJSON_AddStringToObject(power_root, "unit_of_measurement", "W");
        cJSON_AddStringToObject(power_root, "icon", "mdi:flash");
        entity_finish(power_root, "sensor", power_uid, "pump_power");
    }

    // Cumulative kWh, integrated on-device from the pump's reported watts
    // (see channel_energy.c) — the one energy figure on this device that
    // comes from real metering rather than an estimate. RAM-only, so
    // total_increasing lets HA treat the reboot reset as a meter reset.
    {
        char energy_state_topic[MQTT_TOPIC_MAX];
        mqtt_topic(energy_state_topic, sizeof(energy_state_topic), "pump/energy/state");

        cJSON *energy_root = entity_begin("Pump Energy");
        cJSON_AddStringToObject(energy_root, "device_class", "energy");
        cJSON_AddStringToObject(energy_root, "state_class", "total_increasing");
        cJSON_AddStringToObject(energy_root, "unit_of_measurement", "kWh");
        cJSON_AddStringToObject(energy_root, "state_topic", energy_state_topic);
        cJSON_AddStringToObject(energy_root, "value_template", "{{ value_json.energy_kwh }}");
        entity_finish(energy_root, "sensor", energy_uid, "pump_energy");
    }
}

static void publish_service_mode_discovery(void)
{
    char state_topic[MQTT_TOPIC_MAX];
    mqtt_topic(state_topic, sizeof(state_topic), "service_mode/state");

    char uid[64];
    entity_uid(uid, sizeof(uid), "service_mode");

    cJSON *root = entity_begin("Service Mode");
    cJSON_AddStringToObject(root, "state_topic", state_topic);
    cJSON_AddStringToObject(root, "icon", "mdi:wrench");
    entity_finish(root, "binary_sensor", uid, "service_mode");
}

static void publish_cell_running_discovery(void)
{
    char state_topic[MQTT_TOPIC_MAX];
    mqtt_topic(state_topic, sizeof(state_topic), "chlorinator/state");

    char uid[64];
    entity_uid(uid, sizeof(uid), "cell_running");

    cJSON *root = entity_begin("Cell Running");
    cJSON_AddStringToObject(root, "state_topic", state_topic);
    cJSON_AddStringToObject(root, "value_template", "{{ value_json.cell_running }}");
    cJSON_AddStringToObject(root, "device_class", "running");
    entity_finish(root, "binary_sensor", uid, "cell_running");
}

static void publish_backwash_discovery(void)
{
    char state_topic[MQTT_TOPIC_MAX];
    mqtt_topic(state_topic, sizeof(state_topic), "backwash/state");

    char uid[64];
    entity_uid(uid, sizeof(uid), "backwash");

    cJSON *root = entity_begin("Safety Backwash");
    cJSON_AddStringToObject(root, "state_topic", state_topic);
    cJSON_AddStringToObject(root, "icon", "mdi:water-sync");
    entity_finish(root, "binary_sensor", uid, "backwash");
}

// ======================================================
// Individual Discovery Functions (called when items first configured)
// ======================================================

void mqtt_publish_ph_discovery_single(void)                { publish_ph_discovery(); }
void mqtt_publish_orp_discovery_single(void)               { publish_orp_discovery(); }
void mqtt_publish_ph_setpoint_discovery_single(void)       { publish_ph_setpoint_discovery(); }
void mqtt_publish_orp_setpoint_discovery_single(void)      { publish_orp_setpoint_discovery(); }
void mqtt_publish_chlor_output_level_discovery_single(void) { publish_chlor_output_level_discovery(); }
void mqtt_publish_service_mode_discovery_single(void)      { publish_service_mode_discovery(); }
void mqtt_publish_cell_running_discovery_single(void)      { publish_cell_running_discovery(); }
void mqtt_publish_backwash_discovery_single(void)          { publish_backwash_discovery(); }
void mqtt_publish_mode_discovery_single(void)              { publish_mode_discovery(); }

void mqtt_publish_pump_discovery_single(bool include_power_sensors)
{
    publish_pump_discovery(include_power_sensors);
}

void mqtt_publish_channel_discovery_single(int channel_num, const char *channel_name,
                                           bool include_state_entities, bool include_power_sensors,
                                           bool include_pump_mode_select, bool multi_speed_pump,
                                           const char *icon)
{
    ESP_LOGI(TAG, "Publishing discovery for channel %d: %s", channel_num, channel_name);
    publish_channel_discovery(channel_num, channel_name,
                              include_state_entities, include_power_sensors,
                              include_pump_mode_select, multi_speed_pump, icon);
}

void mqtt_publish_system_power_discovery_single(bool include_power_sensors)
{
    publish_system_power_discovery(include_power_sensors);
}

void mqtt_publish_light_discovery_single(int zone_num, const char *zone_name, uint8_t multicolor_light_type)
{
    ESP_LOGI(TAG, "Publishing discovery for light zone %d: %s", zone_num, zone_name ? zone_name : "(unnamed)");
    publish_light_discovery(zone_num, zone_name, multicolor_light_type);
}

// ======================================================
// Valve Select Discovery
// ======================================================

static void publish_valve_discovery(int valve_num, const char *valve_name)
{
    char state_topic[MQTT_TOPIC_MAX];
    char command_topic[MQTT_TOPIC_MAX];
    mqtt_topic(state_topic, sizeof(state_topic), "valve/%d/state", valve_num);
    mqtt_topic(command_topic, sizeof(command_topic), "valve/%d/set", valve_num);

    char uid[64];
    entity_uid(uid, sizeof(uid), "valve%d", valve_num);

    char display_name[48];
    if (valve_name && valve_name[0] != '\0') {
        snprintf(display_name, sizeof(display_name), "%s", valve_name);
    } else {
        snprintf(display_name, sizeof(display_name), "Valve %d", valve_num);
    }

    cJSON *root = entity_begin(display_name);
    cJSON_AddStringToObject(root, "state_topic", state_topic);
    cJSON_AddStringToObject(root, "command_topic", command_topic);

    cJSON *opts = cJSON_CreateArray();
    for (int i = 0; i < OFF_AUTO_ON_COUNT; i++) {
        cJSON_AddItemToArray(opts, cJSON_CreateString(CHANNEL_STATE_NAMES[i]));
    }
    cJSON_AddItemToObject(root, "options", opts);

    cJSON_AddStringToObject(root, "value_template", "{{ value_json.state }}");
    entity_finish(root, "select", uid, "valve_%d", valve_num);
}

void mqtt_publish_valve_discovery_single(int valve_num, const char *valve_name)
{
    ESP_LOGI(TAG, "Publishing discovery for valve %d: %s", valve_num, valve_name ? valve_name : "(unnamed)");
    publish_valve_discovery(valve_num, valve_name);
}

// ======================================================
// Favourite Select Discovery
// ======================================================

static void publish_favourite_discovery(const pool_state_t *state)
{
    char state_topic[MQTT_TOPIC_MAX];
    char command_topic[MQTT_TOPIC_MAX];
    mqtt_topic(state_topic, sizeof(state_topic), "favourite/state");
    mqtt_topic(command_topic, sizeof(command_topic), "favourite/set");

    char uid[64];
    entity_uid(uid, sizeof(uid), "favourite");

    cJSON *root = entity_begin("Favourite");
    cJSON_AddStringToObject(root, "icon", "mdi:pool");
    cJSON_AddStringToObject(root, "state_topic", state_topic);
    cJSON_AddStringToObject(root, "command_topic", command_topic);

    cJSON *opts = cJSON_CreateArray();

    // Without separate pool and spa modes the Touchscreen hides the Pool and
    // Spa built-ins. The user favourites (Favourites 1–6) stay available.
    bool show_pool_spa = !(state && separate_pool_spa_modes_off(state));

    if (show_pool_spa) {
        // Pool (index FAVOURITE_POOL = 0)
        if (state && state->favourites[FAVOURITE_POOL].name_valid && state->favourites[FAVOURITE_POOL].name[0] != '\0') {
            cJSON_AddItemToArray(opts, cJSON_CreateString(state->favourites[FAVOURITE_POOL].name));
        } else {
            cJSON_AddItemToArray(opts, cJSON_CreateString("Pool"));
        }

        // Spa (index FAVOURITE_SPA = 1)
        if (state && state->favourites[FAVOURITE_SPA].name_valid && state->favourites[FAVOURITE_SPA].name[0] != '\0') {
            cJSON_AddItemToArray(opts, cJSON_CreateString(state->favourites[FAVOURITE_SPA].name));
        } else {
            cJSON_AddItemToArray(opts, cJSON_CreateString("Spa"));
        }
    }

    // User favourites (indices 2–7), whatever the separate-modes setting
    for (int i = 2; i < MAX_FAVOURITES; i++) {
        if (!state || !state->favourites[i].enabled_valid || !state->favourites[i].enabled) {
            continue;
        }
        if (state->favourites[i].name_valid && state->favourites[i].name[0] != '\0') {
            cJSON_AddItemToArray(opts, cJSON_CreateString(state->favourites[i].name));
        } else {
            char fallback[24];
            snprintf(fallback, sizeof(fallback), "Favourite %d", i - 1);
            cJSON_AddItemToArray(opts, cJSON_CreateString(fallback));
        }
    }

    // All Off / All Auto (always available)
    cJSON_AddItemToArray(opts, cJSON_CreateString("All Off"));
    cJSON_AddItemToArray(opts, cJSON_CreateString("All Auto"));

    // "No Favourite" is status-only (register 0x20 = 0xFF, no favourite
    // active); it is included so HA renders the state as a valid option, but
    // selecting it sends no bus command (see handle_favourite_command).
    // Deliberately not labelled "None" — HA treats that payload as its
    // set-to-unknown sentinel.
    cJSON_AddItemToArray(opts, cJSON_CreateString("No Favourite"));

    cJSON_AddItemToObject(root, "options", opts);
    entity_finish(root, "select", uid, "favourite");
}

void mqtt_publish_favourite_discovery_single(const pool_state_t *state)
{
    ESP_LOGI(TAG, "Publishing discovery for favourite select");
    publish_favourite_discovery(state);
}

// ======================================================
// Main Discovery Function
// ======================================================

// ======================================================
// Firmware Update Entity Discovery
// ======================================================

static void publish_update_discovery(void)
{
    char state_topic[MQTT_TOPIC_MAX];
    char command_topic[MQTT_TOPIC_MAX];
    mqtt_topic(state_topic, sizeof(state_topic), "update/state");
    mqtt_topic(command_topic, sizeof(command_topic), "update/install");

    char uid[80];
    entity_uid(uid, sizeof(uid), "firmware");

    cJSON *root = entity_begin("System: Update Firmware");
    cJSON_AddStringToObject(root, "device_class", "firmware");
    // State is a JSON payload carrying installed_version/latest_version and
    // in_progress/update_percentage (see firmware_update_publish_mqtt_state).
    cJSON_AddStringToObject(root, "state_topic", state_topic);
    cJSON_AddStringToObject(root, "command_topic", command_topic);
    cJSON_AddStringToObject(root, "payload_install", "INSTALL");
    // Shown on HA's Updates page and in the update dialog (the mdi `icon`
    // option is ignored there). Fetched by the viewing browser, so it must
    // be a publicly reachable URL.
    cJSON_AddStringToObject(root, "entity_picture",
                            "https://raw.githubusercontent.com/"
                            FW_UPDATE_GITHUB_OWNER "/" FW_UPDATE_GITHUB_REPO
                            "/main/main/static/favicon.png");
    // Installable update entities conventionally live in the Configuration
    // section (matches core UpdateEntity's default, which MQTT doesn't apply).
    cJSON_AddStringToObject(root, "entity_category", "config");
    entity_finish(root, "update", uid, "firmware");
}

// Button that asks the device to check GitHub for a new release now instead
// of waiting for the periodic check (the HA update platform has no MQTT
// "check" command of its own).
static void publish_update_check_discovery(void)
{
    char command_topic[MQTT_TOPIC_MAX];
    mqtt_topic(command_topic, sizeof(command_topic), "update/check");

    char uid[80];
    entity_uid(uid, sizeof(uid), "fw_check");

    cJSON *root = entity_begin("System: Check Updates");
    cJSON_AddStringToObject(root, "command_topic", command_topic);
    cJSON_AddStringToObject(root, "icon", "mdi:update");
    // Same section as the Firmware update entity it belongs with.
    cJSON_AddStringToObject(root, "entity_category", "config");
    entity_finish(root, "button", uid, "firmware_check");
}

// Button that reboots the device, mirroring the web UI's reboot button on
// the firmware-update page.
static void publish_reboot_discovery(void)
{
    char command_topic[MQTT_TOPIC_MAX];
    mqtt_topic(command_topic, sizeof(command_topic), "reboot");

    char uid[80];
    entity_uid(uid, sizeof(uid), "reboot");

    cJSON *root = entity_begin("System: Reboot");
    cJSON_AddStringToObject(root, "command_topic", command_topic);
    cJSON_AddStringToObject(root, "device_class", "restart");
    cJSON_AddStringToObject(root, "entity_category", "config");
    entity_finish(root, "button", uid, "reboot");
}

// Button that clears every retained discovery config for this device and
// reboots, so Home Assistant re-creates the entities under the current
// entity_id scheme. Mirrors the web UI's reset button on the firmware-update
// page. The button deletes itself along with the rest and comes back after the
// reboot.
static void publish_ha_reset_discovery(void)
{
    char command_topic[MQTT_TOPIC_MAX];
    mqtt_topic(command_topic, sizeof(command_topic), "ha_reset");

    char uid[80];
    entity_uid(uid, sizeof(uid), "ha_reset");

    cJSON *root = entity_begin("System: Reset HA Entities");
    cJSON_AddStringToObject(root, "command_topic", command_topic);
    cJSON_AddStringToObject(root, "icon", "mdi:tag-multiple");
    cJSON_AddStringToObject(root, "entity_category", "config");
    entity_finish(root, "button", uid, "ha_reset");
}

// The device's own health, in the Diagnostic section of the device page. The
// last boot is a timestamp rather than a counting uptime: HA shows it as
// "3 days ago" and keeps that current itself, where an uptime sensor would
// need republishing every few seconds and fill the recorder for nothing.
static void publish_device_diagnostics_discovery(void)
{
    char state_topic[MQTT_TOPIC_MAX];
    mqtt_topic(state_topic, sizeof(state_topic), "system/diagnostics/state");

    {
        char boot_topic[MQTT_TOPIC_MAX];
        mqtt_topic(boot_topic, sizeof(boot_topic), "system/last_boot/state");

        char uid[80];
        entity_uid(uid, sizeof(uid), "last_boot");

        cJSON *root = entity_begin("System: Last Boot");
        cJSON_AddStringToObject(root, "device_class", "timestamp");
        cJSON_AddStringToObject(root, "state_topic", boot_topic);
        cJSON_AddStringToObject(root, "entity_category", "diagnostic");
        entity_finish(root, "sensor", uid, "last_boot");
    }

    {
        char uid[80];
        entity_uid(uid, sizeof(uid), "wifi_rssi");

        cJSON *root = entity_begin("System: WiFi Signal");
        cJSON_AddStringToObject(root, "device_class", "signal_strength");
        cJSON_AddStringToObject(root, "state_class", "measurement");
        cJSON_AddStringToObject(root, "unit_of_measurement", "dBm");
        cJSON_AddStringToObject(root, "state_topic", state_topic);
        cJSON_AddStringToObject(root, "value_template", "{{ value_json.wifi_rssi }}");
        cJSON_AddStringToObject(root, "entity_category", "diagnostic");
        entity_finish(root, "sensor", uid, "wifi_signal");
    }

    // Free heap now, and its low-water mark since boot: the better leak
    // indicator, as it doesn't depend on when the sample happens to be taken
    static const struct {
        const char *name, *role, *field;
    } HEAP_SENSORS[] = {
        {"System: Free Heap",     "free_heap",     "free_heap"},
        {"System: Min Free Heap", "min_free_heap", "min_free_heap"},
    };
    for (size_t i = 0; i < sizeof(HEAP_SENSORS) / sizeof(HEAP_SENSORS[0]); i++) {
        char uid[80];
        entity_uid(uid, sizeof(uid), "%s", HEAP_SENSORS[i].role);

        // The payload carries exact bytes; HA is given KiB, the figure the
        // web UI shows, and can still convert it to another unit
        char value_template[64];
        snprintf(value_template, sizeof(value_template),
                 "{{ (value_json.%s / 1024) | round(1) }}", HEAP_SENSORS[i].field);

        cJSON *root = entity_begin(HEAP_SENSORS[i].name);
        cJSON_AddStringToObject(root, "device_class", "data_size");
        cJSON_AddStringToObject(root, "state_class", "measurement");
        cJSON_AddStringToObject(root, "unit_of_measurement", "KiB");
        cJSON_AddNumberToObject(root, "suggested_display_precision", 1);
        cJSON_AddStringToObject(root, "icon", "mdi:memory");
        cJSON_AddStringToObject(root, "state_topic", state_topic);
        cJSON_AddStringToObject(root, "value_template", value_template);
        cJSON_AddStringToObject(root, "entity_category", "diagnostic");
        entity_finish(root, "sensor", uid, "%s", HEAP_SENSORS[i].role);
    }
}

void mqtt_publish_update_discovery_single(void)
{
    publish_update_discovery();
    publish_update_check_discovery();
}

void mqtt_publish_discovery(void)
{
    char device_id[32];
    mqtt_get_device_id(device_id, sizeof(device_id));

    ESP_LOGI(TAG, "Publishing Home Assistant discovery messages for device: %s", device_id);

    // A snapshot for the mode and favourite configs below. It goes on the
    // heap: the whole state is too big to copy onto the MQTT task's stack.
    // NULL, when the state can't be read, publishes them as for a system
    // whose settings aren't known yet.
    pool_state_t *snapshot = malloc(sizeof(*snapshot));
    if (snapshot && s_pool_state_mutex &&
        xSemaphoreTake(s_pool_state_mutex, pdMS_TO_TICKS(500)) == pdTRUE) {
        *snapshot = s_pool_state;
        xSemaphoreGive(s_pool_state_mutex);
    } else {
        free(snapshot);
        snapshot = NULL;
    }

    // Note: Per-heater setpoints are NOT published here.
    // They are published individually on first setpoint reading per heater
    // (see mqtt_publish_heater_setpoints in mqtt_publish.c).

    // Note: Per-source temperature sensors are NOT published here.
    // They are published individually on first CMD 0x16 reading from each
    // (source, sensor) pair (see mqtt_publish.c).

    // Note: Heaters are NOT published here.
    // They are published individually when first seen (see mqtt_publish.c)

    // Mode select, unless the Touchscreen says there are no separate pool and
    // spa modes. Offered while the setting is still unknown, as most installs
    // have them.
    if (snapshot && separate_pool_spa_modes_off(snapshot)) {
        mqtt_remove_mode_discovery();
        // Likewise each heater's spa setpoint, in case the setting was read
        // while MQTT was down and the retained entity is still on the broker.
        for (int i = 0; i < MAX_HEATERS; i++) {
            remove_heater_spa_setpoint(i);
        }
    } else {
        publish_mode_discovery();
    }

    // Firmware update entity (GitHub release tracking) + check-now button
    publish_update_discovery();
    publish_update_check_discovery();

    // Reboot and HA-entity-reset buttons
    publish_reboot_discovery();
    publish_ha_reset_discovery();

    // Device diagnostics (last boot, WiFi signal, heap); their states come
    // from the device_diagnostics task, woken on connect
    publish_device_diagnostics_discovery();

    // Note: Channels and lights are NOT published here.
    // They are published individually when first configured (see mqtt_publish.c)

    // Favourite select (snapshot state for dynamic options)
    publish_favourite_discovery(snapshot);
    free(snapshot);

    // Note: Chemistry (pH/ORP readings and setpoints, chlorinator statistics, chlorine output level),
    // pump speed, service mode and Safety Backwash are NOT published here.
    // Each entity is published individually on its first valid reading (see
    // mqtt_publish_chlorinator, mqtt_publish_pump, mqtt_publish_service_mode
    // and mqtt_publish_backwash in mqtt_publish.c), so systems without a
    // chlorinator or variable-speed pump never create the HA entities.

    ESP_LOGI(TAG, "Discovery messages published");
}
