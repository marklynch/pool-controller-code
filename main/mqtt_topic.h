#ifndef MQTT_TOPIC_H
#define MQTT_TOPIC_H

#include <stddef.h>

// Size of a buffer that holds any of this device's topics
#define MQTT_TOPIC_MAX 128

/**
 * Format one of this device's topics, "pool/<device id>/" followed by the
 * suffix formatted from `fmt`, e.g. mqtt_topic(buf, sizeof(buf), "valve/%d/set", 2).
 * Always NUL-terminates; returns the topic's length, or -1 if it was cut short.
 */
int mqtt_topic(char *buf, size_t size, const char *fmt, ...)
    __attribute__((format(printf, 3, 4)));

/**
 * If `topic` (`topic_len` bytes, not NUL-terminated, as esp-mqtt delivers it)
 * is one of this device's topics, return the suffix after "pool/<device id>/"
 * and set *suffix_len; otherwise return NULL.
 */
const char *mqtt_topic_suffix(const char *topic, int topic_len, int *suffix_len);

#endif // MQTT_TOPIC_H
