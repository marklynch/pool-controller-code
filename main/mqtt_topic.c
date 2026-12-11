#include "mqtt_topic.h"
#include "mqtt_poolclient.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

// Room for "pool/", a device ID (at most 31 characters, see below) and "/"
#define TOPIC_PREFIX_SIZE 48

// Write "pool/<device id>/" into buf; returns its length as snprintf does
static int topic_prefix(char *buf, size_t size)
{
    char device_id[32];
    mqtt_get_device_id(device_id, sizeof(device_id));
    return snprintf(buf, size, "pool/%s/", device_id);
}

int mqtt_topic(char *buf, size_t size, const char *fmt, ...)
{
    if (size == 0) {
        return -1;
    }
    int prefix_len = topic_prefix(buf, size);
    if (prefix_len < 0 || (size_t)prefix_len >= size) {
        return -1;
    }

    va_list args;
    va_start(args, fmt);
    int suffix_len = vsnprintf(buf + prefix_len, size - prefix_len, fmt, args);
    va_end(args);
    if (suffix_len < 0 || (size_t)suffix_len >= size - prefix_len) {
        return -1;
    }
    return prefix_len + suffix_len;
}

const char *mqtt_topic_suffix(const char *topic, int topic_len, int *suffix_len)
{
    char prefix[TOPIC_PREFIX_SIZE];
    int prefix_len = topic_prefix(prefix, sizeof(prefix));
    if (prefix_len < 0 || prefix_len >= (int)sizeof(prefix) ||
        topic_len < prefix_len || memcmp(topic, prefix, prefix_len) != 0) {
        return NULL;
    }
    *suffix_len = topic_len - prefix_len;
    return topic + prefix_len;
}
