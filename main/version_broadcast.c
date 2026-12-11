#include "version_broadcast.h"
#include "bus.h"
#include "framing.h"
#include "firmware_version.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_app_desc.h"
#include "esp_log.h"

static const char *TAG = "VER_BCAST";

// First announcement a few seconds after startup, clear of the register
// requester's early Mode read
#define VERSION_BROADCAST_STARTUP_DELAY_MS  5000
// Other devices repeat their 0x0A about every 28-60 s (PROTOCOL.md 0x0A)
#define VERSION_BROADCAST_INTERVAL_MS       60000

static uint8_t clamp_u8(int v)
{
    return v < 0 ? 0 : (v > 0xFF ? 0xFF : (uint8_t)v);
}

static void version_broadcast_task(void *arg)
{
    (void)arg;

    const esp_app_desc_t *app = esp_app_get_description();
    fw_version_t ver;
    firmware_version_parse(app->version, &ver);
    uint8_t major = clamp_u8(ver.major);
    uint8_t minor = clamp_u8(ver.minor);

    // CMD 0x0A Firmware Version broadcast: [major, minor]
    const uint8_t payload[] = {major, minor};
    uint8_t frame[FRAMING_MIN_DATA_LEN + sizeof(payload)];
    int frame_len = framing_build(ADDR_BROADCAST, 0x0A, payload, sizeof(payload), frame, sizeof(frame));

    ESP_LOGI(TAG, "Announcing firmware %s as version %d.%d", app->version, major, minor);

    vTaskDelay(pdMS_TO_TICKS(VERSION_BROADCAST_STARTUP_DELAY_MS));
    for (;;) {
        bus_send_bytes(frame, frame_len);
        vTaskDelay(pdMS_TO_TICKS(VERSION_BROADCAST_INTERVAL_MS));
    }
}

void version_broadcast_start(void)
{
    if (xTaskCreate(version_broadcast_task, "ver_bcast", VERSION_BROADCAST_TASK_STACK, NULL,
                    VERSION_BROADCAST_TASK_PRIORITY, NULL) != pdPASS) {
        ESP_LOGE(TAG, "Failed to start version broadcast task");
    }
}
