/**
 * Mocks for the FreeRTOS, MQTT and register-requester calls the decoder makes,
 * for the harnesses that link the real message_decoder.c and need none of
 * those calls to do anything: the replay test (test_replay.c) and the fuzz
 * harnesses (fuzz/). Unit tests that check what the decoder publishes keep
 * spies of their own instead. The real headers are included so a changed
 * signature fails the build here.
 */

#include <stdint.h>

#include "../main/mqtt_publish.h"
#include "../main/pool_state.h"
#include "../main/register_requester.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

uint32_t xTaskGetTickCount(void) { return 1000; }
BaseType_t xSemaphoreTake(SemaphoreHandle_t s, TickType_t t) { (void)s; (void)t; return pdTRUE; }
void xSemaphoreGive(SemaphoreHandle_t s) { (void)s; }

void mqtt_publish_mode(const pool_state_t *s) { (void)s; }
void mqtt_publish_mode_config(const pool_state_t *s) { (void)s; }
void mqtt_publish_heater(const pool_state_t *s, int i) { (void)s; (void)i; }
void mqtt_publish_gas_heater(const pool_state_t *s, int i) { (void)s; (void)i; }
void mqtt_publish_heater_heating(const pool_state_t *s, int i) { (void)s; (void)i; }
void mqtt_publish_heater_config(const pool_state_t *s, int i) { (void)s; (void)i; }
void mqtt_publish_chlorinator(const pool_state_t *s) { (void)s; }
void mqtt_publish_light(const pool_state_t *s, uint8_t z) { (void)s; (void)z; }
void mqtt_publish_channel(const pool_state_t *s, uint8_t c) { (void)s; (void)c; }
void mqtt_publish_valve(const pool_state_t *s, uint8_t v) { (void)s; (void)v; }
void mqtt_publish_heater_setpoints(const pool_state_t *s, int i) { (void)s; (void)i; }
void mqtt_publish_temperature_reading(const pool_state_t *s, int d, uint8_t i) { (void)s; (void)d; (void)i; }
void mqtt_publish_favourite(const pool_state_t *s) { (void)s; }
void mqtt_publish_resync(const pool_state_t *s) { (void)s; }
void mqtt_publish_pump(const pool_state_t *s) { (void)s; }
void mqtt_publish_service_mode(const pool_state_t *s) { (void)s; }
void mqtt_publish_backwash(const pool_state_t *s) { (void)s; }

void register_requester_notify(void) {}
