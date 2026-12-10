#include "mqtt_poolclient.h"
#include "config.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "nvs.h"
#include <string.h>
#include <stdatomic.h>

// ESP-IDF MQTT component
#include <mqtt_client.h>

// Local headers
#include "device_serial.h"
#include "mqtt_discovery.h"
#include "mqtt_publish.h"
#include "mqtt_commands.h"
#include "firmware_update.h"
#include "led_helper.h"

static const char *TAG = "MQTT_CLIENT";

#define MQTT_NVS_NAMESPACE "mqtt_config"
#define NVS_KEY_ENABLED    "enabled"
#define NVS_KEY_BROKER     "broker"
#define NVS_KEY_PORT       "port"
#define NVS_KEY_USERNAME   "username"
#define NVS_KEY_PASSWORD   "password"

// Global MQTT client handle
static esp_mqtt_client_handle_t s_mqtt_client = NULL;
static atomic_bool s_mqtt_connected = false;
static atomic_bool s_mqtt_started = false;
static atomic_uint s_mqtt_connect_count = 0;
static char s_device_id[32] = {0};

// Forward declarations
static void mqtt_event_handler(void *handler_args, esp_event_base_t base, int32_t event_id, void *event_data);
static void publish_availability(bool online);

// ======================================================
// Device ID Generation
// ======================================================

void mqtt_get_device_id(char *device_id, size_t max_len)
{
    if (s_device_id[0] != '\0') {
        strncpy(device_id, s_device_id, max_len - 1);
        device_id[max_len - 1] = '\0';
        return;
    }

    char serial[DEVICE_SERIAL_LEN];
    device_get_serial(serial, sizeof(serial));
    snprintf(s_device_id, sizeof(s_device_id), "pool_%s", serial);
    strncpy(device_id, s_device_id, max_len - 1);
    device_id[max_len - 1] = '\0';
}

// ======================================================
// NVS Configuration Functions
// ======================================================

bool mqtt_load_config(mqtt_config_t *config)
{
    nvs_handle_t nvs_handle;
    esp_err_t err = nvs_open(MQTT_NVS_NAMESPACE, NVS_READONLY, &nvs_handle);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "MQTT config not found in NVS");
        return false;
    }

    // Load enabled flag
    uint8_t enabled = 0;
    err = nvs_get_u8(nvs_handle, NVS_KEY_ENABLED, &enabled);
    if (err != ESP_OK) {
        nvs_close(nvs_handle);
        return false;
    }
    config->enabled = (enabled != 0);

    // Load broker
    size_t broker_len = sizeof(config->broker);
    err = nvs_get_str(nvs_handle, NVS_KEY_BROKER, config->broker, &broker_len);
    if (err != ESP_OK) {
        nvs_close(nvs_handle);
        return false;
    }

    // Load port
    err = nvs_get_u16(nvs_handle, NVS_KEY_PORT, &config->port);
    if (err != ESP_OK) {
        config->port = MQTT_DEFAULT_PORT;
    }

    // Load username (optional)
    size_t username_len = sizeof(config->username);
    err = nvs_get_str(nvs_handle, NVS_KEY_USERNAME, config->username, &username_len);
    if (err != ESP_OK) {
        config->username[0] = '\0';
    }

    // Load password (optional)
    size_t password_len = sizeof(config->password);
    err = nvs_get_str(nvs_handle, NVS_KEY_PASSWORD, config->password, &password_len);
    if (err != ESP_OK) {
        config->password[0] = '\0';
    }

    nvs_close(nvs_handle);
    ESP_LOGI(TAG, "MQTT config loaded: broker=%s, port=%d, enabled=%d",
             config->broker, config->port, config->enabled);
    return true;
}

esp_err_t mqtt_save_config(const mqtt_config_t *config)
{
    nvs_handle_t nvs_handle;
    esp_err_t err = nvs_open(MQTT_NVS_NAMESPACE, NVS_READWRITE, &nvs_handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to open NVS for writing: %s", esp_err_to_name(err));
        return err;
    }

    // Save enabled flag
    err = nvs_set_u8(nvs_handle, NVS_KEY_ENABLED, config->enabled ? 1 : 0);
    if (err != ESP_OK) goto error;

    // Save broker
    err = nvs_set_str(nvs_handle, NVS_KEY_BROKER, config->broker);
    if (err != ESP_OK) goto error;

    // Save port
    err = nvs_set_u16(nvs_handle, NVS_KEY_PORT, config->port);
    if (err != ESP_OK) goto error;

    // Save username
    err = nvs_set_str(nvs_handle, NVS_KEY_USERNAME, config->username);
    if (err != ESP_OK) goto error;

    // Save password
    err = nvs_set_str(nvs_handle, NVS_KEY_PASSWORD, config->password);
    if (err != ESP_OK) goto error;

    // Commit changes
    err = nvs_commit(nvs_handle);
    if (err != ESP_OK) goto error;

    nvs_close(nvs_handle);
    ESP_LOGI(TAG, "MQTT config saved to NVS");
    return ESP_OK;

error:
    nvs_close(nvs_handle);
    ESP_LOGE(TAG, "Failed to save MQTT config: %s", esp_err_to_name(err));
    return err;
}

// ======================================================
// MQTT Event Handler
// ======================================================

static void mqtt_event_handler(void *handler_args, esp_event_base_t base, int32_t event_id, void *event_data)
{
    esp_mqtt_event_handle_t event = (esp_mqtt_event_handle_t)event_data;

    switch ((esp_mqtt_event_id_t)event_id) {
    case MQTT_EVENT_CONNECTED:
        ESP_LOGI(TAG, "MQTT connected");
        s_mqtt_connected = true;
        // After s_mqtt_connected, so the bus task's resync (prompted by the
        // new count) finds the client ready to publish
        s_mqtt_connect_count++;
        led_set_mqtt_connected();

        // Subscribe to command topics
        char device_id[32];
        mqtt_get_device_id(device_id, sizeof(device_id));

        char topic[128];
        // Subscribe to channel commands (channels 1-MAX_CHANNELS): toggle,
        // power config, and direct mode set
        for (int i = 1; i <= MAX_CHANNELS; i++) {
            snprintf(topic, sizeof(topic), "pool/%s/channel/%d/set", device_id, i);
            esp_mqtt_client_subscribe(s_mqtt_client, topic, 0);
            snprintf(topic, sizeof(topic), "pool/%s/channel/%d/power/set", device_id, i);
            esp_mqtt_client_subscribe(s_mqtt_client, topic, 0);
            snprintf(topic, sizeof(topic), "pool/%s/channel/%d/mode/set", device_id, i);
            esp_mqtt_client_subscribe(s_mqtt_client, topic, 0);
        }

        // Subscribe to light commands (zones 1-MAX_LIGHT_ZONES): state, color and resync
        for (int i = 1; i <= MAX_LIGHT_ZONES; i++) {
            snprintf(topic, sizeof(topic), "pool/%s/light/%d/set", device_id, i);
            esp_mqtt_client_subscribe(s_mqtt_client, topic, 0);
            snprintf(topic, sizeof(topic), "pool/%s/light/%d/color/set", device_id, i);
            esp_mqtt_client_subscribe(s_mqtt_client, topic, 0);
            snprintf(topic, sizeof(topic), "pool/%s/light/%d/resync", device_id, i);
            esp_mqtt_client_subscribe(s_mqtt_client, topic, 0);
        }

        // Subscribe to heater commands: on/off and pool/spa setpoints per heater
        for (int i = 0; i < MAX_HEATERS; i++) {
            snprintf(topic, sizeof(topic), "pool/%s/heater/%d/set", device_id, i);
            esp_mqtt_client_subscribe(s_mqtt_client, topic, 0);
            snprintf(topic, sizeof(topic), "pool/%s/heater/%d/pool_setpoint/set", device_id, i);
            esp_mqtt_client_subscribe(s_mqtt_client, topic, 0);
            snprintf(topic, sizeof(topic), "pool/%s/heater/%d/spa_setpoint/set", device_id, i);
            esp_mqtt_client_subscribe(s_mqtt_client, topic, 0);
        }

        // Subscribe to chlorinator pH/ORP setpoint commands
        snprintf(topic, sizeof(topic), "pool/%s/chlorinator/ph_setpoint/set", device_id);
        esp_mqtt_client_subscribe(s_mqtt_client, topic, 0);
        snprintf(topic, sizeof(topic), "pool/%s/chlorinator/orp_setpoint/set", device_id);
        esp_mqtt_client_subscribe(s_mqtt_client, topic, 0);

        // Subscribe to the system baseline power config
        snprintf(topic, sizeof(topic), "pool/%s/system/power/set", device_id);
        esp_mqtt_client_subscribe(s_mqtt_client, topic, 0);

        // Subscribe to mode command
        snprintf(topic, sizeof(topic), "pool/%s/mode/set", device_id);
        esp_mqtt_client_subscribe(s_mqtt_client, topic, 0);

        // Subscribe to favourite command
        snprintf(topic, sizeof(topic), "pool/%s/favourite/set", device_id);
        esp_mqtt_client_subscribe(s_mqtt_client, topic, 0);

        // Subscribe to valve commands (valves 1-MAX_VALVE_SLOTS)
        for (int i = 1; i <= MAX_VALVE_SLOTS; i++) {
            snprintf(topic, sizeof(topic), "pool/%s/valve/%d/set", device_id, i);
            esp_mqtt_client_subscribe(s_mqtt_client, topic, 0);
        }

        // Subscribe to the firmware-update install and check commands
        snprintf(topic, sizeof(topic), "pool/%s/update/install", device_id);
        esp_mqtt_client_subscribe(s_mqtt_client, topic, 0);
        snprintf(topic, sizeof(topic), "pool/%s/update/check", device_id);
        esp_mqtt_client_subscribe(s_mqtt_client, topic, 0);

        // Subscribe to the reboot and HA-entity-reset commands
        snprintf(topic, sizeof(topic), "pool/%s/reboot", device_id);
        esp_mqtt_client_subscribe(s_mqtt_client, topic, 0);
        snprintf(topic, sizeof(topic), "pool/%s/ha_reset", device_id);
        esp_mqtt_client_subscribe(s_mqtt_client, topic, 0);

        ESP_LOGI(TAG, "Subscribed to command topics");

        // Publish Home Assistant discovery messages
        mqtt_publish_discovery();

        // Publish availability online
        publish_availability(true);

        // Publish the system baseline power (discovery + state). Unlike
        // channels there's no bus event that would trigger it later, so it
        // has to be republished on every connect.
        mqtt_publish_system_power();

        // Publish current firmware-update state so the HA update entity
        // reflects any check that ran before MQTT connected.
        firmware_update_publish_mqtt_state();

        break;

    case MQTT_EVENT_DISCONNECTED:
        ESP_LOGW(TAG, "MQTT disconnected");
        s_mqtt_connected = false;
        led_set_mqtt_disconnected();
        break;

    case MQTT_EVENT_DATA:
        // While an entity reset is running it owns the broker's discovery
        // config topics, which it subscribed to itself. Checked before the log
        // below: that subscription is a wildcard, so every retained discovery
        // config on the broker arrives here, and logging each payload in full
        // would hold up the client task for the length of the collect window.
        if (mqtt_discovery_reset_handle_message(event->topic, event->topic_len, event->data_len)) {
            break;
        }

        ESP_LOGI(TAG, "MQTT data received: topic=%.*s, data=%.*s",
                 event->topic_len, event->topic,
                 event->data_len, event->data);

        // The broker sets RETAIN only when replaying a stored message on
        // subscribe, never on live delivery. Every topic past this point is a
        // one-shot command, so a retained copy would re-run it on each
        // reconnect (a retained reboot is a boot loop). Checked after the
        // entity reset above, which relies on retained discovery configs.
        if (event->retain) {
            ESP_LOGW(TAG, "Ignoring retained command on %.*s - clear it on the broker",
                     event->topic_len, event->topic);
            break;
        }

        // The firmware-update commands are device management, not pool bus
        // commands, so route them here rather than through mqtt_commands.c.
        if (event->topic_len >= 15 &&
            memcmp(event->topic + event->topic_len - 15, "/update/install", 15) == 0) {
            ESP_LOGI(TAG, "Firmware install requested via MQTT");
            firmware_update_start_install(NULL);  // HA update entity installs latest
        } else if (event->topic_len >= 13 &&
                   memcmp(event->topic + event->topic_len - 13, "/update/check", 13) == 0) {
            ESP_LOGI(TAG, "Firmware update check requested via MQTT");
            firmware_update_request_check();  // wakes the check task; runs async
        } else if (event->topic_len >= 7 &&
                   memcmp(event->topic + event->topic_len - 7, "/reboot", 7) == 0) {
            ESP_LOGI(TAG, "Reboot requested via MQTT");
            vTaskDelay(pdMS_TO_TICKS(TASK_DELAY_MS));  // let the log flush
            esp_restart();
        } else if (event->topic_len >= 9 &&
                   memcmp(event->topic + event->topic_len - 9, "/ha_reset", 9) == 0) {
            ESP_LOGW(TAG, "Home Assistant entity reset requested via MQTT");
            mqtt_discovery_reset_start();
        } else {
            // Handle pool control command
            mqtt_handle_command(event->topic, event->topic_len, event->data, event->data_len);
        }
        break;

    case MQTT_EVENT_ERROR:
        ESP_LOGE(TAG, "MQTT error");
        if (event->error_handle->error_type == MQTT_ERROR_TYPE_TCP_TRANSPORT) {
            ESP_LOGE(TAG, "TCP transport error");
        }
        led_set_mqtt_disconnected();
        break;

    default:
        break;
    }
}

// ======================================================
// MQTT Client Lifecycle
// ======================================================

esp_err_t mqtt_client_init(void)
{
    mqtt_config_t config;
    if (!mqtt_load_config(&config)) {
        ESP_LOGW(TAG, "MQTT config not found, skipping initialization");
        return ESP_ERR_NOT_FOUND;
    }

    if (!config.enabled) {
        ESP_LOGI(TAG, "MQTT disabled in config");
        return ESP_ERR_INVALID_STATE;
    }

    // Generate device ID — static so the pointer remains valid for the lifetime of the MQTT client
    static char device_id[32];
    mqtt_get_device_id(device_id, sizeof(device_id));
    ESP_LOGI(TAG, "Device ID: %s", device_id);

    // Build broker URI — static so the pointer remains valid for the lifetime of the MQTT client
    static char broker_uri[256];
    snprintf(broker_uri, sizeof(broker_uri), "mqtt://%s:%d", config.broker, config.port);

    // Build LWT topic — static for the same reason
    static char lwt_topic[128];
    snprintf(lwt_topic, sizeof(lwt_topic), "pool/%s/availability", device_id);

    // Copy credentials into static buffers — config is stack-allocated and must not be
    // pointed to directly, as the MQTT client holds these pointers beyond this function.
    static char s_username[64];
    static char s_password[64];
    strncpy(s_username, config.username, sizeof(s_username) - 1);
    s_username[sizeof(s_username) - 1] = '\0';
    strncpy(s_password, config.password, sizeof(s_password) - 1);
    s_password[sizeof(s_password) - 1] = '\0';

    // Configure MQTT client
    esp_mqtt_client_config_t mqtt_cfg = {
        .broker.address.uri = broker_uri,
        .credentials.client_id = device_id,
        .session.last_will = {
            .topic = lwt_topic,
            .msg = "offline",
            .msg_len = 7,
            .qos = 1,
            .retain = true,
        },
    };

    // Add authentication if configured
    if (s_username[0] != '\0') {
        mqtt_cfg.credentials.username = s_username;
        ESP_LOGI(TAG, "MQTT username configured: %s", s_username);
    } else {
        ESP_LOGI(TAG, "MQTT username: NONE (anonymous)");
    }
    if (s_password[0] != '\0') {
        mqtt_cfg.credentials.authentication.password = s_password;
        ESP_LOGI(TAG, "MQTT password configured: %zu chars", strlen(s_password));
    } else {
        ESP_LOGI(TAG, "MQTT password: NONE");
    }

    s_mqtt_client = esp_mqtt_client_init(&mqtt_cfg);
    if (s_mqtt_client == NULL) {
        ESP_LOGE(TAG, "Failed to initialize MQTT client");
        return ESP_FAIL;
    }

    // Register event handler
    esp_mqtt_client_register_event(s_mqtt_client, ESP_EVENT_ANY_ID, mqtt_event_handler, NULL);

    ESP_LOGI(TAG, "MQTT client initialized: %s", broker_uri);
    return ESP_OK;
}

esp_err_t mqtt_client_start(void)
{
    if (s_mqtt_client == NULL) {
        ESP_LOGW(TAG, "MQTT client not initialized");
        return ESP_ERR_INVALID_STATE;
    }

    if (s_mqtt_started) {
        // Already running. esp-mqtt manages reconnection internally, so this is
        // expected to be called again on every WiFi reconnect — no-op instead
        // of letting esp_mqtt_client_start() log a "Client has started" error.
        return ESP_OK;
    }

    esp_err_t err = esp_mqtt_client_start(s_mqtt_client);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to start MQTT client: %s", esp_err_to_name(err));
        return err;
    }

    s_mqtt_started = true;
    ESP_LOGI(TAG, "MQTT client started");
    return ESP_OK;
}

esp_err_t mqtt_client_stop(void)
{
    if (s_mqtt_client == NULL || !s_mqtt_started) {
        return ESP_OK;
    }

    s_mqtt_connected = false;
    s_mqtt_started = false;

    esp_err_t err = esp_mqtt_client_stop(s_mqtt_client);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Failed to stop MQTT client: %s", esp_err_to_name(err));
    }

    ESP_LOGI(TAG, "MQTT client stopped");
    return err;
}

bool mqtt_client_is_connected(void)
{
    return s_mqtt_connected;
}

unsigned mqtt_client_connect_count(void)
{
    return s_mqtt_connect_count;
}

// ======================================================
// Publishing Functions
// ======================================================

static void publish_availability(bool online)
{
    char device_id[32];
    mqtt_get_device_id(device_id, sizeof(device_id));

    char topic[128];
    snprintf(topic, sizeof(topic), "pool/%s/availability", device_id);

    const char *payload = online ? "online" : "offline";
    mqtt_publish(topic, payload, 1, true);
}

esp_err_t mqtt_publish(const char *topic, const char *payload, int qos, bool retain)
{
    if (s_mqtt_client == NULL || !s_mqtt_connected) {
        return ESP_ERR_INVALID_STATE;
    }

    int msg_id = esp_mqtt_client_publish(s_mqtt_client, topic, payload, 0, qos, retain ? 1 : 0);
    if (msg_id < 0) {
        ESP_LOGE(TAG, "Failed to publish to %s", topic);
        return ESP_FAIL;
    }

    return ESP_OK;
}

esp_err_t mqtt_subscribe(const char *topic, int qos)
{
    if (s_mqtt_client == NULL || !s_mqtt_connected) {
        return ESP_ERR_INVALID_STATE;
    }

    if (esp_mqtt_client_subscribe(s_mqtt_client, topic, qos) < 0) {
        ESP_LOGE(TAG, "Failed to subscribe to %s", topic);
        return ESP_FAIL;
    }

    return ESP_OK;
}

esp_err_t mqtt_unsubscribe(const char *topic)
{
    if (s_mqtt_client == NULL || !s_mqtt_connected) {
        return ESP_ERR_INVALID_STATE;
    }

    if (esp_mqtt_client_unsubscribe(s_mqtt_client, topic) < 0) {
        ESP_LOGE(TAG, "Failed to unsubscribe from %s", topic);
        return ESP_FAIL;
    }

    return ESP_OK;
}
