#ifndef MQTT_COMMANDS_H
#define MQTT_COMMANDS_H

// Subscribe to every command topic in the command table. Call on each
// connect: the client starts each session with no subscriptions.
void mqtt_commands_subscribe(void);

// Handle a message on a command topic: match it against the command table
// and run that command's handler with the payload
void mqtt_handle_command(const char *topic, int topic_len, const char *data, int data_len);

#endif // MQTT_COMMANDS_H
