#ifndef MQTT_PUBLISH_H
#define MQTT_PUBLISH_H

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
#include "pool_state.h"

// Publishers skip what they last sent, and only send an entity's discovery
// once. A publish is dropped while MQTT is down, so after each (re)connect
// the bus task calls mqtt_publish_resync(), which forgets what was sent and
// republishes discovery and state for everything in `current_state`. Returns
// at once when there has been no connect since the last call. Bus task only.
void mqtt_publish_resync(const pool_state_t *current_state);

// Forget everything published, so each publisher's next call sends its
// discovery and state again.
void mqtt_publish_forget(void);

// Publish a heater's pool/spa setpoints and temperature scale to
// `pool/<id>/heater/<index>/setpoints/state` (index 0-based). Triggers the
// heater's setpoint discovery lazily on first publish.
void mqtt_publish_heater_setpoints(const pool_state_t *current_state, int index);

// Publish a single temperature reading from a device's sensor.
// `dev_idx` indexes into `pool_state.seen_devices[]`; `sensor_index` is 1 or 2.
// Topic: `pool/<id>/temperature/<slug>/<index>/state` (multi-sensor),
//        `pool/<id>/temperature/<slug>/state`         (single-sensor; index ignored).
void mqtt_publish_temperature_reading(const pool_state_t *current_state, int dev_idx, uint8_t sensor_index);

// Publish heater state from pool state (index 0-based)
void mqtt_publish_heater(const pool_state_t *current_state, int index);

// Publish whether the heater's output is energised (heating_valid) to
// pool/<id>/heater/<index>/action/state, as {"action": HEATER_ACTION_HEATING
// or _IDLE}.
// Triggers the Heater <n> Action sensor's discovery lazily on first publish.
void mqtt_publish_heater_heating(const pool_state_t *current_state, int index);

// Publish gas heater detailed status (status, water_flow, locked_out, burner) as JSON
// to pool/<id>/heater/<index>/gas_status/state. Called only when gas_heater_valid is set.
void mqtt_publish_gas_heater(const pool_state_t *current_state, int index);

// Act on a change to a heater's configuration (registers 0xC8 / 0xCC). A
// configured heater publishes the state held back until now; an unconfigured
// one has its entities retracted. The heater publishers above publish nothing
// for a heater that isn't configured.
void mqtt_publish_heater_config(const pool_state_t *current_state, int index);

// Publish mode (Pool/Spa) from pool state
void mqtt_publish_mode(const pool_state_t *current_state);

// Act on a change to the "Use separate pool and spa modes" setting (register
// 0x64): offer the Pool/Spa mode select and the heater spa setpoints while it
// is on, and retract them while it is off; the favourite select drops the
// Pool / Spa built-ins while it is off (user favourites stay).
void mqtt_publish_mode_config(const pool_state_t *current_state);

// Publish channel state by ID (1-8) from pool state
void mqtt_publish_channel(const pool_state_t *current_state, uint8_t channel_id);

// Publish a channel's cumulative energy (kWh) to pool/<id>/channel/<N>/energy/state.
// Called periodically by channel_energy's accumulator task.
void mqtt_publish_channel_energy(uint8_t channel_id, double energy_kwh);

// Publish the system baseline's configured/live wattage to
// pool/<id>/system/power/state, along with its discovery. Call on MQTT connect
// and whenever the configured baseline changes.
void mqtt_publish_system_power(void);

// Publish the system baseline's cumulative energy (kWh) to
// pool/<id>/system/energy/state. Called by channel_energy's accumulator task.
void mqtt_publish_system_energy(double energy_kwh);

// Publish the device's WiFi signal (dBm), free heap and minimum free heap
// since boot (bytes) to pool/<id>/system/diagnostics/state. Called by the
// device_diagnostics task.
void mqtt_publish_device_diagnostics(int rssi, uint32_t free_heap, uint32_t min_free_heap);

// Publish the boot time, an ISO 8601 timestamp, to
// pool/<id>/system/last_boot/state (retained). Called by the device_diagnostics
// task once per MQTT connection, once NTP has set the clock.
esp_err_t mqtt_publish_last_boot(const char *iso_timestamp);

// Publish light zone state (1-4) from pool state
void mqtt_publish_light(const pool_state_t *current_state, uint8_t zone);

// Publish chlorinator data (pH and ORP) from pool state
void mqtt_publish_chlorinator(const pool_state_t *current_state);

// Publish pump telemetry (speed/RPM and, when the pump reports it, watts)
// from pool state
void mqtt_publish_pump(const pool_state_t *current_state);

// Publish the pump's cumulative energy (kWh) to pool/<id>/pump/energy/state.
// Called periodically by channel_energy's accumulator task. The pump meters
// itself, so this total is independent of the Filter channel's — that one
// covers only what the channel's configured estimate accounts for.
void mqtt_publish_pump_energy(double energy_kwh);

// Publish valve state by number (1-based) from pool state
void mqtt_publish_valve(const pool_state_t *current_state, uint8_t valve_num);

// Publish favourite select state; re-triggers discovery if options changed
void mqtt_publish_favourite(const pool_state_t *state);

// Publish controller service mode (ON/OFF) from pool state
void mqtt_publish_service_mode(const pool_state_t *current_state);

// Publish the VX 11S v3 chlorinator's Safety Backwash state (ON/OFF) from pool state
void mqtt_publish_backwash(const pool_state_t *current_state);

#endif // MQTT_PUBLISH_H
