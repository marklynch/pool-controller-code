#ifndef TCP_BRIDGE_H
#define TCP_BRIDGE_H

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
#include "framing.h"

/**
 * Callback function types for TCP bridge
 */

// Called when UART data needs to be read
// Returns number of bytes read, or 0 if none available
typedef int (*tcp_bridge_uart_read_fn)(uint8_t *buffer, size_t max_len, uint32_t timeout_ms);

// Called when a hex string command should be sent to UART
// Returns number of bytes sent, or -1 on error
typedef int (*tcp_bridge_uart_write_fn)(const char *hex_string);

// Called when a message is received from UART for decoding/logging
// Returns true if message was decoded (suppress raw hex output)
typedef bool (*tcp_bridge_decode_fn)(const uint8_t *data, int len);

// Called when the RX LED should flash
typedef void (*tcp_bridge_led_flash_fn)(void);

// Called when the reassembly layer resyncs (discards data), with the framing
// result that caused it (one framing_result_is_resync() accepts). NO_START and
// BUFFER_OVERFLOW discard a run of bytes; the BAD_* results step the window
// forward by a single byte and retry. data/len are the bytes that triggered
// the resync, so the caller can capture the lost frame for diagnostics.
typedef void (*tcp_bridge_resync_fn)(framing_result_t result, const uint8_t *data, int len);

/**
 * Configuration structure for TCP bridge
 */
typedef struct {
    uint16_t port;                           // TCP port to listen on
    tcp_bridge_uart_read_fn uart_read;       // UART read callback
    tcp_bridge_uart_write_fn uart_write;     // UART write callback
    tcp_bridge_decode_fn decode_message;     // Message decoder callback
    tcp_bridge_led_flash_fn led_flash_rx;    // RX LED callback (can be NULL)
    tcp_bridge_resync_fn on_resync;          // Framing resync callback (can be NULL)
} tcp_bridge_config_t;

/**
 * Load the stored "TCP server enabled" setting (default TCP_BRIDGE_DEFAULT_ON).
 * Call before WiFi starts, since mDNS reads it when it registers its services.
 */
void tcp_bridge_init(void);

/**
 * Whether the TCP server (port 7373) is enabled. Bus reading and decoding run
 * either way; this only controls the network listener and its log mirror.
 */
bool tcp_bridge_get_enabled(void);

/**
 * Enable or disable the TCP server and store the setting. Takes effect on the
 * bridge task's next loop: disabling drops any connected client and closes
 * the listening socket. Does not touch the mDNS advertisement.
 */
void tcp_bridge_set_enabled(bool enabled);

/**
 * Start the TCP bridge server
 *
 * Creates a FreeRTOS task that:
 * - Reads and decodes the bus (always)
 * - Listens for TCP clients on the configured port (while enabled)
 * - Forwards UART data to connected TCP clients as hex strings
 * - Accepts hex string commands from TCP clients and sends to UART
 *
 * @param config Bridge configuration (copied internally, can be freed after call)
 * @return ESP_OK on success, error code otherwise
 */
esp_err_t tcp_bridge_start(const tcp_bridge_config_t *config);

/**
 * Stop the TCP bridge server
 *
 * @return ESP_OK on success, error code otherwise
 */
esp_err_t tcp_bridge_stop(void);

#endif // TCP_BRIDGE_H
