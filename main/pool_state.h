#ifndef POOL_STATE_H
#define POOL_STATE_H

#include "config.h"
#include "framing.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"

// Channel states (channel_states.c). The first OFF_AUTO_ON_COUNT entries are
// also the code space of the protocol's 0/1/2 state fields (light zone state,
// valve state, solar mode).
#define CHANNEL_STATE_OFF    0
#define CHANNEL_STATE_AUTO   1
#define CHANNEL_STATE_ON     2
#define CHANNEL_STATE_LOW    3
#define CHANNEL_STATE_MEDIUM 4
#define CHANNEL_STATE_HIGH   5
#define CHANNEL_STATE_COUNT  6
#define OFF_AUTO_ON_COUNT    3
extern const char *const CHANNEL_STATE_NAMES[];

// Name of a channel state code (0-5), or "Unknown"
const char *channel_state_name(uint8_t state);

// Name of an Off/Auto/On state code (0-2), or "Unknown"
const char *off_auto_on_name(uint8_t state);

// State code of a name from the first `count` CHANNEL_STATE_NAMES entries
// (exact length, case-insensitive), or -1 if it matches none
int channel_state_parse(const char *payload, int payload_len, int count);

// Lighting colors
#define LIGHTING_COLOR_COUNT 51
extern const char *const LIGHTING_COLOR_NAMES[];

// Lighting zone preset names
#define LIGHT_ZONE_NAME_COUNT 6
extern const char *const LIGHT_ZONE_NAME_TABLE[];

// Gas heater status names (indexed by gas_heater_status_t)
#define HEATER_STATUS_NAME_COUNT 7
extern const char *const HEATER_STATUS_NAMES[];

// Gas heater burner state names (indexed by gas_heater_burner_state_t)
#define BURNER_STATE_NAME_COUNT 3
extern const char *const BURNER_STATE_NAMES[];

// Channel type codes (PROTOCOL.md 0x0B "Channel Types")
typedef enum {
    CHANNEL_TYPE_UNUSED           = 0x00, // Unused/unconfigured channel
    CHANNEL_TYPE_FILTER           = 0x01,
    CHANNEL_TYPE_CLEANING         = 0x02,
    CHANNEL_TYPE_HEATER_PUMP      = 0x03,
    CHANNEL_TYPE_BOOSTER          = 0x04,
    CHANNEL_TYPE_WATERFALL        = 0x05,
    CHANNEL_TYPE_FOUNTAIN         = 0x06,
    CHANNEL_TYPE_SPA_PUMP         = 0x07,
    CHANNEL_TYPE_SOLAR            = 0x08,
    CHANNEL_TYPE_BLOWER           = 0x09,
    CHANNEL_TYPE_SWIMJET          = 0x0A,
    CHANNEL_TYPE_JETS             = 0x0B,
    CHANNEL_TYPE_SPA_JETS         = 0x0C,
    CHANNEL_TYPE_OVERFLOW         = 0x0D,
    CHANNEL_TYPE_SPILLWAY         = 0x0E,
    CHANNEL_TYPE_AUDIO            = 0x0F,
    CHANNEL_TYPE_HOT_SEAT         = 0x10,
    CHANNEL_TYPE_HEATER_POWER     = 0x11,
    CHANNEL_TYPE_CUSTOM_NAME      = 0x12,
    CHANNEL_TYPE_SECONDARY_HEATER = 0xFB, // Heater 2's power channel (handled separately, like CHANNEL_TYPE_HEATER)
    CHANNEL_TYPE_SOLAR_CONTROLLER = 0xFC, // Dedicated temperature-controlled Solar
    CHANNEL_TYPE_HEATER           = 0xFD, // Channel is a heater (handled separately)
    CHANNEL_TYPE_LIGHT_ZONE       = 0xFE, // Channel is a lighting zone (handled separately)
} channel_type_t;

// Struct definitions
typedef struct {
    uint8_t id;
    char name[32];
    channel_type_t type;
    uint8_t category;  // 1=Pool equipment, 2=Light, 3=Controlled Heater Power, 5=Secondary Heater (register 0xF5+, slot 0x01); 0 if not yet received
    uint8_t state;
    bool active;       // true if currently running (e.g. turned on by timer)
    bool configured;
} channel_state_t;

typedef struct {
    uint8_t zone;
    uint8_t state;
    uint8_t color;
    uint8_t name_id;    // Preset name code (0x00=Pool, 0x01=Spa, etc.)
    bool active;
    bool multicolor;          // true if zone supports colour-changing (0xA0+ Slot 0x01 = 0x01)
    bool multicolor_valid;    // true once a 0xA0+ multicolor message has been received
    bool name_valid;          // true once a 0xB0+ name message has been received
    bool configured;
} lighting_state_t;

typedef struct {
    char name[32];      // Label string (from register 0xD0+, Slot 0x02); empty if not yet received
    uint8_t state;      // 0=Off, 1=Auto, 2=On (same encoding as channel state)
    bool active;        // true if currently running
    bool configured;    // true if this slot is occupied by a configured valve
} valve_state_t;

typedef enum {
    BURNER_OFF,
    BURNER_IGNITING,
    BURNER_ALIGHT,
} gas_heater_burner_state_t;

typedef enum {
    HEATER_OFF,
    HEATER_ON_NO_FLOW,
    HEATER_IGNITING,
    HEATER_HEATING,
    HEATER_SETPOINT_REACHED,
    HEATER_COOLDOWN,
    HEATER_LOCKED_OUT,
} gas_heater_status_t;

typedef struct {
    bool valid;

    // The heater's on/off setting: register 0xE6 (Heater 1) / 0xE9 (Heater 2),
    // the register the switch writes. It stays on while the thermostat holds
    // the heater off at the setpoint; see `heating`.
    bool on;

    // Whether the heater's power output is energised now (CMD 0x12 bit 0 from
    // the Connect 8/10, for a Connect Inbuilt Heater 1 only). Clears when the
    // water reaches the setpoint and sets again when it needs heat, with `on`
    // unchanged.
    bool heating;
    bool heating_valid;

    // Temperature setpoints (per heater): 0xE7/0xE8 (Heater 1), 0xEA/0xEB (Heater 2)
    uint8_t pool_setpoint;     // °C
    uint8_t spa_setpoint;      // °C
    uint8_t pool_setpoint_f;   // °F
    uint8_t spa_setpoint_f;    // °F
    // Per-circuit receipt. A responder may answer for one circuit and not the
    // other (the heater setpoint registers are read one at a time), so these
    // are what tells the register requester which register is still missing.
    // Use heater_setpoint_valid() for "has any setpoint arrived".
    bool pool_setpoint_valid;
    bool spa_setpoint_valid;

    // These fields are only valid for gas heaters. 
    // Some may be valid for other types, this is not yet experimentally verified.
    bool gas_heater_valid;
    gas_heater_burner_state_t burner_state;
    bool water_flow_detected;
    bool locked_out;
    bool general_service_required;
    bool ignition_service_required;
    bool cooling_available;
    gas_heater_status_t status;
    // End gas heater fields
} pool_heater_t;

// True once either circuit's setpoint has been received.
static inline bool heater_setpoint_valid(const pool_heater_t *heater)
{
    return heater->pool_setpoint_valid || heater->spa_setpoint_valid;
}

typedef struct {
    uint8_t timer_num;      // 1-based timer number
    uint8_t start_hour;
    uint8_t start_minute;
    uint8_t stop_hour;
    uint8_t stop_minute;
    uint8_t days;           // Bitmask: bit0=Mon, bit1=Tue, ..., bit6=Sun; 0x7F=every day
    bool valid;
} timer_state_t;

// Register label storage entry
typedef struct {
    uint8_t reg_id;      // Register identifier (byte 10 from message)
    char label[32];      // Label string
    bool valid;          // True if this entry has been populated
} register_label_t;

// Seen-device registry entry: one slot per distinct source address observed
// on the bus. Name is resolved at output time via get_device_name(); firmware
// version is populated by handle_firmware_version when a CMD 0x0A is seen.
//
// Temperature sensors hosted by a device (when it broadcasts CMD 0x16) hang
// off this entry directly. `has_temp_sensors` and `single_sensor_source` are
// committed at the first CMD 0x16, from its payload length (LEN 0x0D = single,
// LEN 0x0E = dual); the latter drives the MQTT topic shape so it stays stable
// across the device's lifetime. Each reading sets or clears the per-sensor
// `connected` flag; the reading itself is only meaningful while it is set.
typedef struct {
    uint8_t addr_hi;
    uint8_t addr_lo;
    bool fw_version_valid;
    uint8_t fw_version_major;
    uint8_t fw_version_minor;
    uint32_t decoded_count;     // Frames from this source that decode_message handled
    uint32_t unknown_count;     // Frames from this source that fell through to handle_unknown

    // Temperature sensors (populated from CMD 0x16; see message_decoder.c)
    bool has_temp_sensors;      // True once this source has sent a CMD 0x16
    uint8_t temp1;              // Sensor 1 reading in °C
    uint8_t temp2;              // Sensor 2 reading in °C (multi-sensor sources only)
    bool temp1_connected;       // Latest CMD 0x16 reported sensor 1 connected
    bool temp2_connected;       // Latest CMD 0x16 reported sensor 2 connected
    bool single_sensor_source;  // True if this source only ever broadcasts temp1 (LEN 0x0D)
    uint8_t unclamped_temp[2];  // Latest CMD 0x31 byte per sensor; tells a CMD 0x16
                                // 0x00 (not connected) from a genuine 0°C
} seen_device_t;

// Viron Chlorinator statistics (registers 0xE0-0xE6, slot 0x0B), in register
// order; index = register - REG_ID_CHLOR_CELL_RUNNING_TIME
typedef enum {
    CHLOR_STAT_CELL_RUNNING_TIME = 0,   // hours
    CHLOR_STAT_LOW_SALT_RUNNING_TIME,   // hours
    CHLOR_STAT_LOWEST_PH,               // pH * 10
    CHLOR_STAT_HIGHEST_PH,              // pH * 10
    CHLOR_STAT_LOWEST_ORP,              // mV
    CHLOR_STAT_HIGHEST_ORP,             // mV
    CHLOR_STAT_PREV_DAY_CELL_LOAD,      // %
    CHLOR_STAT_COUNT
} chlor_stat_t;

// pH statistics are stored x10; the rest are whole units
static inline bool chlor_stat_is_ph(chlor_stat_t stat)
{
    return stat == CHLOR_STAT_LOWEST_PH || stat == CHLOR_STAT_HIGHEST_PH;
}

// Operating mode values (CMD 0x14 status broadcast and register 0x65; note
// CMD 0x2A uses inverted Pool/Spa values)
#define MODE_SPA   0x00
#define MODE_POOL  0x01

// Favourite values (shared by CMD 0x2A commands and active_favourite).
// Pool/Spa are built-ins at values 0x00/0x01; user favourites are 0x02-0x07.
// All Off/All Auto are momentary actions: the controller never reports them in the
// Active Favourite register (0x20) — All Off reports as Pool, All Auto as none.
#define FAVOURITE_POOL     0x00
#define FAVOURITE_SPA      0x01
#define FAVOURITE_ALL_OFF  0x80
#define FAVOURITE_ALL_AUTO 0x81
#define FAVOURITE_NONE     0xFF  // no favourite active (register 0x20, slot 0x03)

// Multicolor light type selection (register 0xF0, slot 0x01) — system-wide light model
#define MULTICOLOR_LIGHT_TYPE_SLX   0x00
#define MULTICOLOR_LIGHT_TYPE_DELTA 0x01
#define MULTICOLOR_LIGHT_TYPE_NONE  0xFF  // no multicolor light configured

// Heater 1 type (register 0xC8, slot 0x00)
#define HEATER1_TYPE_NONE             0x00
#define HEATER1_TYPE_GENUS            0x01  // Genus - smart-control heater on the bus (Genus, Viron, HiNRG, ICI)
#define HEATER1_TYPE_CONNECT_INBUILT  0x03  // Power switched through a controller channel

typedef struct {
    char name[32];        // Label from register 0x31+index, slot 0x03
    bool enabled;         // Enable flag from register 0x21+index, slot 0x03
    bool name_valid;      // True once label has been received
    bool enabled_valid;   // True once enable flag has been received
} favourite_t;

// Internet Gateway network interfaces (CMD 0x37 network config, byte 11)
#define GATEWAY_IFACE_WIRED  0x00
#define GATEWAY_IFACE_WIFI   0x01
#define MAX_GATEWAY_IFACES   2

// Network config status flags (CMD 0x37 network config, byte 13)
#define GATEWAY_IFACE_FLAG_ENABLED      0x01
#define GATEWAY_IFACE_FLAG_INITIALIZED  0x02
#define GATEWAY_IFACE_FLAG_LINKED       0x04  // Connected to a network (independent of the IP)

// Chlorinator status byte (CMD 0x12) bits
#define CHLOR_STATUS_FLAG_LOW_SALT      0x10  // Bit 4: possibly low salt, to be confirmed (see PROTOCOL.md)

typedef struct {
    uint8_t ip[4];          // IPv4 address bytes (0.0.0.0 = no address)
    uint8_t signal_level;   // WiFi signal level (0-100); reads 0 on the wired interface
    bool enabled;
    bool initialized;
    bool linked;
    bool valid;             // True once a network config has been received for this interface
} gateway_iface_t;

typedef struct {
    // Temperature setpoints now live per-heater on heaters[] (pool_heater_t);
    // per-source temperature readings live on seen_device_t entries.
    bool temp_scale_fahrenheit;

    // Heaters (up to MAX_HEATERS)
    pool_heater_t heaters[MAX_HEATERS];

    // Heater configuration, as the Touchscreen reports it. Heater 1's type
    // (register 0xC8, slot 0x00) is a HEATER1_TYPE_* code; a second heater
    // (register 0xCC, slot 0x00) can only be Connect Inbuilt, so it is a flag.
    uint8_t heater1_type;
    bool heater1_type_valid;
    bool heater2_configured;
    bool heater2_configured_valid;

    // Mode
    uint8_t mode;  // MODE_SPA (0x00) or MODE_POOL (0x01)
    bool mode_valid;

    // Touchscreen's "Use separate pool and spa modes" setting (register 0x64,
    // slot 0x00). While it is off, there is no Pool/Spa mode to switch.
    bool separate_pool_spa_modes;
    bool separate_pool_spa_modes_valid;

    // Channels (up to MAX_CHANNELS)
    channel_state_t channels[MAX_CHANNELS];
    uint8_t num_channels;

    // A dedicated Solar channel (type 0xFC) leaves its CMD 0x0B tuple at
    // FC 00 00 even while running. CMD 0x2C carries its selected mode;
    // Connect 10 CMD 0x12 payload[1] bit 2 reports actual output activity.
    uint8_t solar_mode;       // 0=Off, 1=Auto, 2=On
    bool solar_mode_valid;
    bool solar_active;
    bool solar_active_valid;

    // Valves (up to MAX_VALVE_SLOTS)
    valve_state_t valves[MAX_VALVE_SLOTS];
    uint8_t num_valve_slots;

    // Lighting (up to MAX_LIGHT_ZONES)
    lighting_state_t lighting[MAX_LIGHT_ZONES];

    // System-wide multicolor light type selection (register 0xF0, slot 0x01): MULTICOLOR_LIGHT_TYPE_*
    uint8_t multicolor_light_type;
    bool multicolor_light_type_valid;

    // Register labels (general storage for register names like favourites, etc.)
    register_label_t register_labels[MAX_REGISTER_LABELS];

    // Favourite slots (Pool, Spa, Fav1–Fav6)
    favourite_t favourites[MAX_FAVOURITES];
    uint8_t active_favourite;    // 0x00=Pool, 0x01=Spa, 0x02-0x07=Fav1-6, 0x80=AllOff, 0x81=AllAuto, 0xFF=none (FAVOURITE_NONE)
    bool active_favourite_valid;

    // Device serial number
    uint32_t serial_number;
    bool serial_number_valid;

    // Internet Gateway network config, one per interface (GATEWAY_IFACE_*)
    gateway_iface_t gateway_ifaces[MAX_GATEWAY_IFACES];

    // Internet Gateway communications status
    uint16_t gateway_comms_status;
    bool gateway_comms_status_valid;

    // Pump
    uint16_t pump_speed;       // Current pump speed in RPM (from device 0x00A0)
    bool pump_speed_valid;
    uint16_t pump_power_watts; // Current pump power in Watts
    bool pump_power_watts_valid;
    uint32_t pump_reading_ms;  // When the last CMD 0x3B arrived (ms since boot)
    // True once a genuine Viron XT pump telemetry message (CMD 0x3B, source
    // 0x00A0) has been decoded — the signal that "this install has a
    // variable-speed pump reporting its own readings". Unlike the _valid flags
    // above, it is never set by the Filter-channel-inactive zeroing workaround,
    // which is precisely what gates that workaround: on a plain single-speed
    // pump, which never sends CMD 0x3B, zeroing would invent readings from
    // nothing and publish pump entities for a pump that reports nothing.
    // Persisted in NVS and restored at boot, so it holds before the first
    // broadcast (~60 s) of a new boot.
    bool pump_telemetry_seen;
    // Whether the pump's latest CMD 0x3B carried power as well as speed. Gates
    // zeroing the power when the Filter channel turns off, so a speed-only pump
    // never gets a power reading. Persisted and restored like the flag above.
    bool pump_reports_power;

    // Chlorinator
    uint16_t ph_setpoint;      // pH * 10 (e.g., 74 = 7.4)
    uint16_t ph_reading;       // pH * 10
    uint16_t orp_setpoint;     // mV
    uint16_t orp_reading;      // mV
    bool ph_valid;
    bool orp_valid;
    uint32_t ph_reading_ms;    // When ph_reading arrived (ms since boot)
    uint32_t orp_reading_ms;   // When orp_reading arrived (ms since boot)
    bool ph_setpoint_valid;
    bool orp_setpoint_valid;
    uint8_t chlor_mode;        // CMD 0x12 status byte, mostly unknown (see PROTOCOL.md)
    bool chlor_mode_valid;
    uint32_t chlor_stats[CHLOR_STAT_COUNT];   // Chlorinator statistics, indexed by chlor_stat_t
    bool chlor_stats_valid[CHLOR_STAT_COUNT];
    uint8_t chlor_output_level;       // Chlorine output level 1–8 (from VX 11S v3, address 0x0081)
    bool chlor_output_level_valid;

    // VX 11S v3 (0x0081) Safety Backwash: on at each CMD 0x1C 01, off at 0x1C 00
    // or once no 0x1C has arrived for BACKWASH_TIMEOUT_MS. Valid once the chlorinator has been heard
    // (its CMD 0x12 status), so the entity exists before the first backwash.
    bool backwash_active;
    bool backwash_valid;
    uint32_t backwash_last_ms;        // When the last CMD 0x1C arrived (ms since boot)

    // Controller time/clock
    uint8_t controller_minutes;
    uint8_t controller_hours;
    uint8_t controller_day_of_week; // 0=Monday, 6=Sunday
    uint32_t controller_time_ms;    // When the last CMD 0xFD arrived (ms since boot)
    bool controller_time_valid;

    // Controller service mode (CMD 0x12 status bitfield, bit 1)
    bool service_mode;
    bool service_mode_valid;

    // Seen devices (one slot per distinct source address observed)
    seen_device_t seen_devices[MAX_SEEN_DEVICES];
    uint8_t num_seen_devices;

    // Total decoded / unknown message counts across all sources
    uint32_t messages_decoded_total;
    uint32_t messages_unknown_total;

    // Frame resync events counted in the bridge reassembly layer. These are
    // byte-level recovery events, not messages: the discarded bytes never reach
    // the decoder, so they are tracked separately from messages_* above. A clean
    // stutter typically costs one resync; sustained noise costs one per byte
    // stepped. resyncs counts each kind, indexed by framing_result_t (only
    // the results framing_result_is_resync() accepts are ever counted), and
    // resyncs_total is their sum.
    uint32_t resyncs_total;
    uint32_t resyncs[FRAMING_RESULT_COUNT];

    // Timers (up to MAX_TIMERS)
    timer_state_t timers[MAX_TIMERS];

    // Last update timestamp (milliseconds since boot)
    uint32_t last_update_ms;
} pool_state_t;

// Whether heater slot `index` (0 = Heater 1, 1 = Heater 2) is configured, from
// the Touchscreen's heater configuration registers (0xC8, 0xCC). Sets *known
// to false, and returns false, until that register has been received.
static inline bool heater_configured(const pool_state_t *state, int index, bool *known)
{
    if (index == 0) {
        *known = state->heater1_type_valid;
        return state->heater1_type_valid && state->heater1_type != HEATER1_TYPE_NONE;
    }
    *known = state->heater2_configured_valid;
    return state->heater2_configured_valid && state->heater2_configured;
}

// Whether the Touchscreen has reported its "Use separate pool and spa modes"
// setting (register 0x64) as off. With it off, the Touchscreen offers no
// Pool/Spa mode, no Pool / Spa favourites (user favourites remain), and a single
// (pool) setpoint per heater.
// False while the setting is still unknown.
static inline bool separate_pool_spa_modes_off(const pool_state_t *state)
{
    return state->separate_pool_spa_modes_valid && !state->separate_pool_spa_modes;
}

// Global pool state (defined in main.c).
// Only the bus task writes it (the message decoder and the resync counters),
// always holding s_pool_state_mutex. The bus task reads it without the lock;
// every other task must take the mutex to read it, and must never write it.
extern pool_state_t s_pool_state;
extern SemaphoreHandle_t s_pool_state_mutex;

#endif // POOL_STATE_H
