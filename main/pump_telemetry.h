#ifndef PUMP_TELEMETRY_H
#define PUMP_TELEMETRY_H

#include <stdbool.h>

/**
 * Persistence for "this install has a pump that reports its own speed" (CMD
 * 0x3B broadcasts, roughly once a minute) and "that pump also reports its
 * power" (only the longer form of the broadcast carries it). The live flags are
 * pool_state_t.pump_telemetry_seen and pump_reports_power; this module only
 * keeps them across reboots.
 *
 * The broadcast is the only evidence, so without persistence a reboot would
 * forget it until the next one arrives, and turning the pump off in that
 * window would leave its last speed and power published indefinitely.
 */

// Whether a pump broadcast was ever seen, as stored. Call once at startup, to
// seed pool_state_t.pump_telemetry_seen before the decoder runs.
bool pump_telemetry_load_seen(void);

// Store that a pump broadcast has been seen. The caller calls this when the
// live flag first becomes true, so NVS is written once ever, not on every
// broadcast.
void pump_telemetry_save_seen(void);

// Whether the pump's broadcasts carry power, as stored. Call once at startup, to
// seed pool_state_t.pump_reports_power. An install that saw a pump before this
// was stored has no answer yet: it is taken to report power, so its Home
// Assistant power entities aren't removed, until the next broadcast settles it.
bool pump_telemetry_load_reports_power(bool telemetry_seen);

// Store whether the pump's broadcasts carry power. The caller calls this on the
// first broadcast ever and when the answer changes, not on every broadcast.
void pump_telemetry_save_reports_power(bool reports_power);

#endif // PUMP_TELEMETRY_H
