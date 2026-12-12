#ifndef DEVICE_DIAGNOSTICS_H
#define DEVICE_DIAGNOSTICS_H

// Starts a low-priority background task that periodically logs heap statistics
// (current free, minimum-free watermark since boot, and largest free block)
// and publishes the device's own diagnostics to Home Assistant: WiFi signal,
// free heap, minimum free heap and the time of the last boot.
//
// The point is diagnostic history: a slow leak or growing fragmentation shows
// up as a downward trend in free/largest-block over hours or days, visible in
// the console, the TCP log stream and Home Assistant's history *before* it
// exhausts the heap and crashes — which is exactly the information you can't
// recover from a device that has already locked up.
void device_diagnostics_start(void);

// Wake the task to publish now rather than at its next periodic run. Called on
// each MQTT connect, so a fresh connection (or a broker that lost its retained
// messages) gets the states straight away, and when NTP sets the clock, since
// the last-boot time can't be worked out before then. Safe from any task;
// a no-op before the task has started, whose first run publishes anyway.
void device_diagnostics_wake(void);

#endif // DEVICE_DIAGNOSTICS_H
