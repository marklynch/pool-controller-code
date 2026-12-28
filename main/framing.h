#ifndef FRAMING_H
#define FRAMING_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "config.h"
#include "device_address.h"

#define FRAMING_START_BYTE             0x02  // First byte of every frame
#define FRAMING_END_BYTE               0x03  // Last byte of every frame
#define FRAMING_PAYLOAD_OFFSET         10    // First payload byte, after the 10-byte header
#define FRAMING_NO_DATA_LEN            11    // A frame with no data: header + END, exactly
#define FRAMING_MIN_DATA_LEN           12    // A frame with data: header + data checksum + END, plus payload
#define FRAMING_TYPE_WITH_DATA         0x80  // Frame type byte 5 of a frame with data (byte 6 is always 0x00)
#define FRAMING_TYPE_NO_DATA           0x00  // Frame type byte 5 of a frame with no data

typedef enum {
    FRAMING_NEED_MORE_DATA,        // incomplete, wait for more bytes
    FRAMING_NO_START_BYTE,         // no 0x02 found, buffer cleared
    FRAMING_BAD_HEADER_CHECKSUM,   // header checksum mismatch, resynced by 1
    FRAMING_BAD_FRAME_TYPE,        // bytes 5-6 not 0x80 0x00 or 0x00 0x00, resynced by 1
    FRAMING_BAD_LENGTH,            // length field out of range, resynced by 1
    FRAMING_BAD_END_BYTE,          // end byte not 0x03, resynced by 1
    FRAMING_BAD_DATA_CHECKSUM,     // data checksum mismatch, resynced by 1
    FRAMING_FRAME_READY,           // valid frame written to out_frame
    FRAMING_BUFFER_OVERFLOW,       // buffer filled without a complete frame, cleared. Never
                                   // returned by framing_process_next: the bridge reports it
                                   // when framing_add_bytes refuses a chunk
    FRAMING_RESULT_COUNT
} framing_result_t;

// True for the results that discard bytes (every one but NEED_MORE_DATA and
// FRAME_READY), which the status page counts and the Unknown Messages page
// captures
static inline bool framing_result_is_resync(framing_result_t result)
{
    return result != FRAMING_NEED_MORE_DATA && result != FRAMING_FRAME_READY;
}

/**
 * Name of a result, e.g. "no_start" or "header_checksum": the /status resync
 * counter key and the Unknown Messages page's reason. Formats "result_<n>" in
 * `buf` for a value outside the enum.
 */
const char *framing_result_name(framing_result_t result, char *buf, size_t buf_size);

// The frame type bytes (offsets 5-6) determine the shape of the rest of the
// frame. A frame with data (0x80 0x00) always carries a data-checksum byte
// (offset N-2), even with zero payload bytes, so its minimum length is 12.
// A frame with no data (0x00 0x00) carries no payload and no separate
// data-checksum byte at all - it's exactly 11 bytes (header + END), and
// byte 9 is purely the header checksum. Shared between the reassembly layer
// (framing.c) and the decoder (message_decoder.c), which both need to branch
// on this classification rather than re-deriving it from raw frame type bytes.
typedef enum {
    FRAME_WITH_DATA,  // frame type bytes 0x80 0x00
    FRAME_NO_DATA,    // frame type bytes 0x00 0x00
    FRAME_INVALID,    // anything else
} framing_packet_type_t;

/**
 * Classify a frame's type bytes (offsets 5-6) into a packet type.
 */
framing_packet_type_t framing_classify_packet(uint8_t frame_type_hi, uint8_t frame_type_lo);

// Frames carrying a secret: the Touchscreen writing the Internet Gateway's
// WiFi password (CMD 0x3A register write to register 0xD1, slot 0x07). The
// value bytes after register and slot are masked wherever a frame is logged
// as hex, so the password never reaches the console, port 7373 or the web
// Debug Log (whose downloads are meant for public bug reports).
#define FRAMING_CMD_REGISTER_WRITE     0x3A
#define FRAMING_SECRET_REG_ID          0xD1
#define FRAMING_SECRET_SLOT            0x07
#define FRAMING_SECRET_VALUE_OFFSET    12    // First value byte, after register ID and slot

// A damaged frame can't be masked by position, so framing_add_bytes also marks
// secret bytes as they arrive: those after CMD, register and slot at their usual
// spacing, any two of the three being enough in case one is the damaged byte.
// The marks survive resyncs and reads that split the frame. Marked bytes are
// logged as "**" and handed back for capture as FRAMING_REDACTED_BYTE; valid
// frames are always handed back unchanged.
#define FRAMING_SECRET_MATCH_LEN       5     // CMD, LEN, header checksum, register, slot
#define FRAMING_SECRET_MAX_LEN         66    // Longest WiFi password (64) + data checksum + END
#define FRAMING_REDACTED_BYTE          0x2A  // '*'

// Each byte formats as "XX ": two hex digits and a space
#define FRAMING_HEX_CHARS_PER_BYTE     3

/**
 * Format a frame as space-separated hex ("02 00 50 ... 03 ") for logging,
 * writing secret value bytes (see FRAMING_SECRET_*) as "**". Writes whole
 * bytes only and always NUL-terminates; returns the string length.
 */
int framing_format_hex(const uint8_t *frame, int len, char *out, size_t out_size);

/**
 * framing_format_hex() for the first n bytes of a frame frame_len bytes long,
 * such as a frame stored cut short. Secret value bytes among them are masked
 * as for the whole frame.
 */
int framing_format_hex_prefix(const uint8_t *frame, int frame_len, int n,
                              char *out, size_t out_size);

/**
 * Build a frame from this firmware (ADDR_SELF) to `dst` in `out`,
 * filling in LEN and both checksums. A NULL `payload` builds a frame with no
 * data (frame type 00 00, 11 bytes, `n` ignored); otherwise a frame with data
 * carrying the `n` payload bytes. Returns the frame length, or -1 if the frame
 * doesn't fit in `out_size` or in the one-byte LEN field.
 */
int framing_build(uint16_t dst, uint8_t cmd, const uint8_t *payload, int n,
                  uint8_t *out, size_t out_size);

// Context structure holding the reassembly buffer
typedef struct {
    uint8_t buffer[BUS_MESSAGE_MAX_SIZE];
    bool secret[BUS_MESSAGE_MAX_SIZE];         // Marks the secret bytes of buffer
    int len;
    uint8_t recent[FRAMING_SECRET_MATCH_LEN];  // Last bytes received, newest last
    int secret_left;                           // Bytes still to mark as secret
} framing_buffer_t;

/**
 * Initialize a framing buffer context.
 */
void framing_init(framing_buffer_t *fb);

/**
 * Add bytes to the framing buffer.
 * Returns true if bytes were successfully added, false if buffer is full.
 */
bool framing_add_bytes(framing_buffer_t *fb, const uint8_t *data, int len);

/**
 * Empty the buffer, writing the discarded bytes to out_frame and out_len
 * (either may be NULL) with secret bytes redacted. Unlike framing_init, keeps
 * track of a secret whose remaining bytes haven't arrived yet.
 */
void framing_discard(framing_buffer_t *fb, uint8_t *out_frame, int *out_len);

/**
 * Extract one complete message from the reassembly buffer.
 * On FRAMING_FRAME_READY the frame is written to out_frame and out_len; on
 * every other resync result (NO_START / BAD_*) the bytes that triggered the
 * resync are written there instead, so the caller can capture them, with
 * secret bytes redacted.
 * FRAMING_NEED_MORE_DATA means stop and wait; all other results mean call
 * again immediately.
 */
framing_result_t framing_process_next(framing_buffer_t *fb, uint8_t *out_frame, int *out_len);

#endif // FRAMING_H
