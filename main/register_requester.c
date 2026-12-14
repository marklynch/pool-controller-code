#include "register_requester.h"
#include "message_decoder.h"
#include "bus.h"
#include "framing.h"
#include "pool_state.h"
#include "config.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_log.h"
#include <stdio.h>
#include <string.h>

static const char *TAG = "REG_REQ";
static pool_state_t *s_state = NULL;
static SemaphoreHandle_t s_mutex = NULL;

// Wait this long at startup before checking — gives the gateway time to announce itself
#define STARTUP_DELAY_MS     55000
// Delay between individual requests in a sequence
#define REQUEST_INTERVAL_MS  250
// How long to wait before re-checking if data is still missing
#define RETRY_INTERVAL_MS    60000
// The Pool/Spa mode is read soon after startup, since the Touchscreen only
// broadcasts it (CMD 0x14) about once a minute and mode commands are refused
// until it is known. Retried in case a request or its reply is lost to a bus
// collision.
#define MODE_READ_DELAY_MS   2000
#define MODE_READ_RETRY_MS   3000
#define MODE_READ_ATTEMPTS   5
// How long to let the controller apply a write before reading the register back
#define READBACK_DELAY_MS    1000
// Pending read-backs / wake-ups waiting to be serviced by the task
#define REQUEST_QUEUE_LEN    8
// How many sweeps to ask for a heater setpoint before giving up on it. Only a
// slot the heater configuration registers (0xC8, 0xCC) say is configured is
// asked, but it can still go unanswered, e.g. a Genus heater selected with
// none on the bus.
#define HEATER_SETPOINT_MAX_ATTEMPTS 5
// Without a Gateway, the Touchscreen never re-sends timers or favourites in its
// register cycle, and sends nothing when they are edited at the Touchscreen, so
// they are re-read on this interval to pick up such edits.
#define CONFIG_REFRESH_INTERVAL_MS   (20 * 60 * 1000)

// A unit of work posted to the task. `rescan` requests a fresh check for
// missing data; otherwise the entry names a register to read back.
typedef struct {
    uint8_t reg_id;
    uint8_t slot;
    bool    rescan;
} reg_request_t;

static QueueHandle_t s_queue = NULL;

// Broadcast a CMD 0x39 Register Request: [register, slot]
static void send_request(uint8_t reg_id, uint8_t slot, const char *description)
{
    const uint8_t payload[] = {reg_id, slot};
    uint8_t frame[FRAMING_MIN_DATA_LEN + sizeof(payload)];
    int frame_len = framing_build(ADDR_BROADCAST, 0x39, payload, sizeof(payload), frame, sizeof(frame));
    ESP_LOGI(TAG, "Requesting %s: register 0x%02X slot 0x%02X", description, reg_id, slot);
    bus_send_bytes(frame, frame_len);
    vTaskDelay(pdMS_TO_TICKS(REQUEST_INTERVAL_MS));
}

// The setpoint registers to sweep for, one entry per heater circuit (all slot
// 0x00): Heater 1 is 0xE7/0xE8, Heater 2 is 0xEA/0xEB — not a contiguous
// stride, so spell them out.
static const struct {
    uint8_t reg_id;
    uint8_t heater_idx;
    bool    is_pool;
    const char *desc;
} HEATER_SETPOINT_REGS[] = {
    {REG_ID_HEATER1_POOL_SETPOINT, 0, true,  "heater 1 pool setpoint"},
    {REG_ID_HEATER1_SPA_SETPOINT,  0, false, "heater 1 spa setpoint"},
    {REG_ID_HEATER2_POOL_SETPOINT, 1, true,  "heater 2 pool setpoint"},
    {REG_ID_HEATER2_SPA_SETPOINT,  1, false, "heater 2 spa setpoint"},
};
#define HEATER_SETPOINT_REG_COUNT \
    (sizeof(HEATER_SETPOINT_REGS) / sizeof(HEATER_SETPOINT_REGS[0]))
_Static_assert(MAX_HEATERS == 2,
               "HEATER_SETPOINT_REGS needs an entry per heater circuit");

// Each heater's on/off setting register (slot 0x00), indexed by heater. How
// often the Touchscreen sends one unprompted varies by install, from about
// once a minute to about every 8 minutes, and with a second heater configured
// its register cycle carries Heater 2's registers instead of Heater 1's, so
// without a read a heater's switch state can stay unknown for minutes, or
// for good.
static const uint8_t HEATER_STATE_REGS[MAX_HEATERS] = {
    REG_ID_HEATER1_ONOFF, REG_ID_HEATER2_ONOFF,
};
_Static_assert(MAX_HEATERS == 2,
               "HEATER_STATE_REGS needs an entry per heater");

// Sweeps spent asking for each setpoint register, indexed as
// HEATER_SETPOINT_REGS. Task-local state: only ever touched from
// register_requester_task().
static uint8_t s_heater_setpoint_attempts[HEATER_SETPOINT_REG_COUNT];
// Sweeps that have asked for each heater's on/off setting, capped like the
// setpoints at HEATER_SETPOINT_MAX_ATTEMPTS. Task-local, like the above.
static uint8_t s_heater_state_attempts[MAX_HEATERS];

static bool mode_known(void)
{
    bool valid = false;
    if (s_mutex && xSemaphoreTake(s_mutex, pdMS_TO_TICKS(500)) == pdTRUE) {
        valid = s_state->mode_valid;
        xSemaphoreGive(s_mutex);
    }
    return valid;
}

// Read the Mode register until the mode is known, from a reply or a 0x14
// broadcast. Runs whether or not a gateway is present: the gateway doesn't
// poll this register.
static void read_mode_at_startup(void)
{
    vTaskDelay(pdMS_TO_TICKS(MODE_READ_DELAY_MS));
    for (int attempt = 1; attempt <= MODE_READ_ATTEMPTS && !mode_known(); attempt++) {
        send_request(REG_ID_MODE, 0x00, "Pool/Spa mode");
        vTaskDelay(pdMS_TO_TICKS(MODE_READ_RETRY_MS));
    }
}

static void register_requester_task(void *arg)
{
    TickType_t start = xTaskGetTickCount();
    read_mode_at_startup();

    ESP_LOGI(TAG, "Task started, waiting %d ms for Internet Gateway...", STARTUP_DELAY_MS);
    TickType_t elapsed = xTaskGetTickCount() - start;
    if (elapsed < pdMS_TO_TICKS(STARTUP_DELAY_MS)) {
        vTaskDelay(pdMS_TO_TICKS(STARTUP_DELAY_MS) - elapsed);
    }

    // The first sweep reads whatever is missing; refreshes start one interval later.
    TickType_t last_config_refresh = xTaskGetTickCount();

    while (1) {
        // Snapshot the relevant state under the mutex
        bool gateway_present = false;
        bool timers_valid[MAX_TIMERS] = {0};
        bool light_configured[MAX_LIGHT_ZONES] = {0};
        bool light_multicolor_valid[MAX_LIGHT_ZONES] = {0};
        bool light_name_valid[MAX_LIGHT_ZONES] = {0};
        bool valve_configured[MAX_VALVE_SLOTS] = {0};
        bool valve_label_valid[MAX_VALVE_SLOTS] = {0};
        bool fav_enabled_valid[MAX_FAVOURITES] = {0};
        bool fav_name_valid[MAX_FAVOURITES] = {0};
        bool heater_pool_setpoint_valid[MAX_HEATERS] = {0};
        bool heater_spa_setpoint_valid[MAX_HEATERS] = {0};
        bool heater_state_valid[MAX_HEATERS] = {0};
        bool heater_is_configured[MAX_HEATERS] = {0};
        bool heater_config_known[MAX_HEATERS] = {0};
        bool separate_modes_known = false;

        if (s_mutex && xSemaphoreTake(s_mutex, pdMS_TO_TICKS(500)) == pdTRUE) {
            for (int i = 0; i < MAX_GATEWAY_IFACES; i++) {
                gateway_present |= s_state->gateway_ifaces[i].valid;
            }
            for (int i = 0; i < MAX_TIMERS; i++) {
                timers_valid[i] = s_state->timers[i].valid;
            }
            for (int i = 0; i < MAX_LIGHT_ZONES; i++) {
                light_configured[i]       = s_state->lighting[i].configured;
                light_multicolor_valid[i] = s_state->lighting[i].multicolor_valid;
                light_name_valid[i]       = s_state->lighting[i].name_valid;
            }
            for (int i = 0; i < MAX_VALVE_SLOTS; i++) {
                valve_configured[i] = s_state->valves[i].configured;
                uint8_t reg_id = REG_ID_VALVE_LABEL_0 + i;
                for (int j = 0; j < MAX_REGISTER_LABELS; j++) {
                    if (s_state->register_labels[j].valid &&
                        s_state->register_labels[j].reg_id == reg_id) {
                        valve_label_valid[i] = true;
                        break;
                    }
                }
            }
            for (int i = 0; i < MAX_FAVOURITES; i++) {
                fav_enabled_valid[i] = s_state->favourites[i].enabled_valid;
                fav_name_valid[i]    = s_state->favourites[i].name_valid;
            }
            for (int i = 0; i < MAX_HEATERS; i++) {
                heater_pool_setpoint_valid[i] = s_state->heaters[i].pool_setpoint_valid;
                heater_spa_setpoint_valid[i]  = s_state->heaters[i].spa_setpoint_valid;
                heater_state_valid[i]         = s_state->heaters[i].valid;
                heater_is_configured[i] = heater_configured(s_state, i, &heater_config_known[i]);
            }
            separate_modes_known = s_state->separate_pool_spa_modes_valid;
            xSemaphoreGive(s_mutex);
        }

        // Request the heater configuration registers (Heater 1 Type, Heater 2
        // Configured) until they arrive, whether or not a Gateway is present:
        // nothing about the heaters is assumed until they are known, and the
        // Gateway's own polling of them can take several minutes.
        if (!heater_config_known[0]) {
            send_request(REG_ID_HEATER1_TYPE, 0x00, "heater 1 type");
        }
        if (!heater_config_known[1]) {
            send_request(REG_ID_HEATER2_CONFIGURED, 0x00, "heater 2 configured");
        }
        // Likewise the separate pool/spa modes setting, which decides whether
        // the mode select is offered; otherwise it waits for the Touchscreen's
        // ~8-minute register cycle.
        if (!separate_modes_known) {
            send_request(REG_ID_SEPARATE_POOL_SPA_MODES, 0x00, "separate pool/spa modes");
        }

        if (gateway_present) {
            ESP_LOGI(TAG, "Internet Gateway present, no other requests needed");
        } else {
            // Once the refresh interval has passed, re-read timers and
            // favourites even when already valid (see
            // CONFIG_REFRESH_INTERVAL_MS).
            TickType_t now = xTaskGetTickCount();
            bool refresh_due = (now - last_config_refresh) >= pdMS_TO_TICKS(CONFIG_REFRESH_INTERVAL_MS);
            if (refresh_due) {
                last_config_refresh = now;
                ESP_LOGI(TAG, "Refreshing timers and favourites");
            }

            // Request missing timers, or all of them on a refresh
            int timers_to_read = 0;
            for (int i = 0; i < MAX_TIMERS; i++) {
                if (refresh_due || !timers_valid[i]) timers_to_read++;
            }
            if (timers_to_read > 0) {
                ESP_LOGI(TAG, "Requesting %d timer(s)", timers_to_read);
                for (int i = 0; i < MAX_TIMERS; i++) {
                    if (refresh_due || !timers_valid[i]) {
                        char desc[16];
                        snprintf(desc, sizeof(desc), "timer %d", i + 1);
                        send_request(REG_ID_TIMER_0 + i, 0x04, desc);
                    }
                }
            }

            // Request missing light zone multicolor and name for configured zones
            for (int i = 0; i < MAX_LIGHT_ZONES; i++) {
                if (!light_configured[i]) continue;

                if (!light_multicolor_valid[i]) {
                    ESP_LOGI(TAG, "Requesting missing light %d zone multicolor", i + 1);
                    char desc[24];
                    snprintf(desc, sizeof(desc), "light %d multicolor", i + 1);
                    send_request(REG_ID_LIGHT_ZONE_MULTICOLOR_0 + i, 0x01, desc);
                }
                if (!light_name_valid[i]) {
                    ESP_LOGI(TAG, "Requesting missing light %d zone name", i + 1);
                    char desc[24];
                    snprintf(desc, sizeof(desc), "light %d name", i + 1);
                    send_request(REG_ID_LIGHT_ZONE_NAME_0 + i, 0x01, desc);
                }
            }

            // Request missing valve labels for configured valves. No refresh
            // needed: the Touchscreen broadcasts a label edited at it.
            for (int i = 0; i < MAX_VALVE_SLOTS; i++) {
                if (!valve_configured[i]) continue;
                if (!valve_label_valid[i]) {
                    ESP_LOGI(TAG, "Requesting missing valve %d label", i + 1);
                    char desc[24];
                    snprintf(desc, sizeof(desc), "valve %d label", i + 1);
                    send_request(REG_ID_VALVE_LABEL_0 + i, 0x02, desc);
                }
            }

            // Request missing favourite enable flags and labels (all 8 slots),
            // or all of them on a refresh
            for (int i = 0; i < MAX_FAVOURITES; i++) {
                if (refresh_due || !fav_enabled_valid[i]) {
                    char desc[32];
                    snprintf(desc, sizeof(desc), "favourite %d enable", i);
                    send_request(REG_ID_FAVOURITE_ENABLE_0 + i, 0x03, desc);
                }
                if (refresh_due || !fav_name_valid[i]) {
                    char desc[32];
                    snprintf(desc, sizeof(desc), "favourite %d label", i);
                    send_request(REG_ID_FAVOURITE_LABEL_0 + i, 0x03, desc);
                }
            }

            // Request missing heater setpoints. On an install with no Gateway
            // whose touchscreen does not broadcast CMD 0x17, nothing else ever
            // populates them — the only other request is the read-back after an
            // MQTT setpoint write, so the value stays absent until the user
            // changes it from Home Assistant. The CMD 0x38 response carries the
            // heater slot in its register ID, so whichever device answers
            // (touchscreen or the heater itself) lands in the right slot.
            // Only a slot the configuration registers say is configured is
            // asked: the touchscreen never answers an unconfigured one, and
            // until the registers arrive the next sweep will know.
            for (size_t i = 0; i < HEATER_SETPOINT_REG_COUNT; i++) {
                int idx = HEATER_SETPOINT_REGS[i].heater_idx;
                if (!heater_is_configured[idx]) continue;
                bool have = HEATER_SETPOINT_REGS[i].is_pool
                                ? heater_pool_setpoint_valid[idx]
                                : heater_spa_setpoint_valid[idx];
                if (have) continue;
                if (s_heater_setpoint_attempts[i] >= HEATER_SETPOINT_MAX_ATTEMPTS) continue;
                s_heater_setpoint_attempts[i]++;

                ESP_LOGI(TAG, "Requesting missing %s (attempt %d/%d)",
                         HEATER_SETPOINT_REGS[i].desc,
                         s_heater_setpoint_attempts[i], HEATER_SETPOINT_MAX_ATTEMPTS);
                send_request(HEATER_SETPOINT_REGS[i].reg_id, 0x00,
                             HEATER_SETPOINT_REGS[i].desc);
            }

            // Request each configured heater's missing on/off setting.
            for (int i = 0; i < MAX_HEATERS; i++) {
                if (!heater_is_configured[i] || heater_state_valid[i]) continue;
                if (s_heater_state_attempts[i] >= HEATER_SETPOINT_MAX_ATTEMPTS) continue;
                s_heater_state_attempts[i]++;

                char desc[24];
                snprintf(desc, sizeof(desc), "heater %d state", i + 1);
                ESP_LOGI(TAG, "Requesting missing %s (attempt %d/%d)", desc,
                         s_heater_state_attempts[i], HEATER_SETPOINT_MAX_ATTEMPTS);
                send_request(HEATER_STATE_REGS[i], 0x00, desc);
            }
        }

        // Serve queued read-backs until the retry interval elapses, then loop
        // round and re-check for missing data. A rescan request ends the wait
        // early. Read-backs are served whether or not a gateway is present.
        TickType_t remaining = pdMS_TO_TICKS(RETRY_INTERVAL_MS);
        while (remaining > 0) {
            reg_request_t req;
            TickType_t wait_start = xTaskGetTickCount();
            if (xQueueReceive(s_queue, &req, remaining) != pdTRUE) {
                break;  // retry interval elapsed
            }
            TickType_t waited = xTaskGetTickCount() - wait_start;
            remaining = (waited >= remaining) ? 0 : remaining - waited;

            if (req.rescan) {
                break;
            }

            // Give the controller time to apply the write it is following.
            vTaskDelay(pdMS_TO_TICKS(READBACK_DELAY_MS));
            char desc[32];
            snprintf(desc, sizeof(desc), "read-back of 0x%02X", req.reg_id);
            send_request(req.reg_id, req.slot, desc);
        }
    }
}

void register_requester_notify(void)
{
    if (!s_queue) return;

    reg_request_t req = { .rescan = true };
    xQueueSend(s_queue, &req, 0);
}

void register_requester_read_back(uint8_t reg_id, uint8_t slot)
{
    if (!s_queue) return;

    reg_request_t req = { .reg_id = reg_id, .slot = slot, .rescan = false };
    if (xQueueSend(s_queue, &req, 0) != pdTRUE) {
        ESP_LOGW(TAG, "Read-back queue full, dropping 0x%02X/0x%02X", reg_id, slot);
    }
}

void register_requester_start(pool_state_t *pool_state, SemaphoreHandle_t state_mutex)
{
    s_state = pool_state;
    s_mutex = state_mutex;
    s_queue = xQueueCreate(REQUEST_QUEUE_LEN, sizeof(reg_request_t));
    if (!s_queue) {
        ESP_LOGE(TAG, "Failed to create request queue");
        return;
    }
    if (xTaskCreate(register_requester_task, "reg_req", REGISTER_REQUESTER_TASK_STACK, NULL,
                    REGISTER_REQUESTER_TASK_PRIORITY, NULL) != pdPASS) {
        ESP_LOGE(TAG, "Failed to start register requester task");
    }
}
