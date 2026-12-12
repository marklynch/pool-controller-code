#include "device_diagnostics.h"

#include "config.h"
#include "mqtt_poolclient.h"
#include "mqtt_publish.h"
#include "system_clock.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_heap_caps.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "esp_log.h"
#include <time.h>

static const char *TAG = "DIAGNOSTICS";

// How often to log heap stats and publish the diagnostics. Long enough that
// the overhead (one log line, one small publish) is negligible and the HA
// recorder isn't filled with rows carrying no news, short enough to give
// useful resolution on a multi-day downward trend.
#define DIAGNOSTICS_INTERVAL_MS  (5 * 60 * 1000)

static TaskHandle_t s_task = NULL;

// The boot time, worked out once the clock is first set; 0 until then
static time_t s_boot_time = 0;

// The MQTT connection the last-boot time was last published on. It is
// published once per connection: retained, so it needs no republishing while
// the connection lasts, but a broker restarted without persistence loses it.
static unsigned s_boot_published_connect = 0;

static void publish_last_boot(void)
{
    if (s_boot_time == 0) {
        time_t now = time(NULL);
        if (!clock_is_set(now)) {
            return;  // NTP hasn't set the clock yet; its sync wakes us
        }
        s_boot_time = now - (time_t)(esp_timer_get_time() / 1000000);
    }

    unsigned connect = mqtt_client_connect_count();
    if (connect == s_boot_published_connect) {
        return;
    }

    // ISO 8601 with an explicit offset, as HA's timestamp device class needs
    struct tm tm_utc;
    gmtime_r(&s_boot_time, &tm_utc);
    char iso[32];
    strftime(iso, sizeof(iso), "%Y-%m-%dT%H:%M:%S+00:00", &tm_utc);

    if (mqtt_publish_last_boot(iso) == ESP_OK) {
        s_boot_published_connect = connect;
    }
}

static void publish_diagnostics(uint32_t free_now, uint32_t free_min)
{
    if (!mqtt_client_is_connected()) {
        return;
    }

    // No RSSI while the station is down, but then MQTT is down too
    wifi_ap_record_t ap_info;
    if (esp_wifi_sta_get_ap_info(&ap_info) == ESP_OK) {
        mqtt_publish_device_diagnostics(ap_info.rssi, free_now, free_min);
    }

    publish_last_boot();
}

static void device_diagnostics_task(void *arg)
{
    (void)arg;
    for (;;) {
        // free_now    — heap available right now
        // free_min    — lowest free heap seen since boot (leak/pressure watermark)
        // largest     — largest single allocatable block; a gap between this and
        //               free_now that widens over time indicates fragmentation
        uint32_t free_now = esp_get_free_heap_size();
        uint32_t free_min = esp_get_minimum_free_heap_size();
        size_t   largest  = heap_caps_get_largest_free_block(MALLOC_CAP_8BIT);

        ESP_LOGI(TAG, "heap: free=%lu B, min_free=%lu B, largest_block=%u B",
                 (unsigned long)free_now, (unsigned long)free_min, (unsigned)largest);

        publish_diagnostics(free_now, free_min);

        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(DIAGNOSTICS_INTERVAL_MS));
    }
}

void device_diagnostics_start(void)
{
    // Low priority: this task is never time-critical
    if (xTaskCreate(device_diagnostics_task, "diagnostics", DIAGNOSTICS_TASK_STACK, NULL,
                    DIAGNOSTICS_TASK_PRIORITY, &s_task) != pdPASS) {
        ESP_LOGE(TAG, "Failed to create diagnostics task");
    }
}

void device_diagnostics_wake(void)
{
    if (s_task != NULL) {
        xTaskNotifyGive(s_task);
    }
}
