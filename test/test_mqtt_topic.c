/**
 * Unit tests for mqtt_topic (topic formatting and prefix matching)
 */

#include <stdio.h>
#include <string.h>
#include "../main/mqtt_topic.h"

void mqtt_get_device_id(char *out, size_t size) { snprintf(out, size, "pool_ab12"); }

static int failures = 0;

#define CHECK(cond, msg) do { \
    printf("  %s: %s\n", (cond) ? "PASS" : "FAIL", msg); \
    if (!(cond)) failures++; \
} while (0)

int main(void)
{
    printf("MQTT topic tests\n");

    char buf[MQTT_TOPIC_MAX];
    int len = mqtt_topic(buf, sizeof(buf), "valve/%d/set", 2);
    CHECK(strcmp(buf, "pool/pool_ab12/valve/2/set") == 0 && len == (int)strlen(buf),
          "formats the suffix under the device prefix");

    len = mqtt_topic(buf, sizeof(buf), "availability");
    CHECK(strcmp(buf, "pool/pool_ab12/availability") == 0, "formats a fixed suffix");

    char small[20];
    len = mqtt_topic(small, sizeof(small), "valve/%d/set", 2);
    CHECK(len == -1 && strlen(small) < sizeof(small), "reports a cut-short topic, still terminated");

    char tiny[8];
    len = mqtt_topic(tiny, sizeof(tiny), "x");
    CHECK(len == -1 && strlen(tiny) < sizeof(tiny), "reports a buffer too small for the prefix");

    const char *topic = "pool/pool_ab12/mode/set";
    int suffix_len = 0;
    const char *suffix = mqtt_topic_suffix(topic, (int)strlen(topic), &suffix_len);
    CHECK(suffix && suffix_len == 8 && strncmp(suffix, "mode/set", 8) == 0,
          "finds the suffix of one of this device's topics");

    // Not NUL-terminated: esp-mqtt topics carry a length instead
    const char raw[] = {'p','o','o','l','/','p','o','o','l','_','a','b','1','2','/','x','Y'};
    suffix = mqtt_topic_suffix(raw, 16, &suffix_len);
    CHECK(suffix && suffix_len == 1 && suffix[0] == 'x', "uses the topic length, not a terminator");

    topic = "pool/other/mode/set";
    CHECK(mqtt_topic_suffix(topic, (int)strlen(topic), &suffix_len) == NULL,
          "rejects another device's topic");

    topic = "pool/pool_ab1";
    CHECK(mqtt_topic_suffix(topic, (int)strlen(topic), &suffix_len) == NULL,
          "rejects a topic shorter than the prefix");

    printf("%s\n", failures ? "FAILED" : "All MQTT topic tests passed");
    return failures ? 1 : 0;
}
