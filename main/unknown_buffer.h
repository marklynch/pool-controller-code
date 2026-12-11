#ifndef UNKNOWN_BUFFER_H
#define UNKNOWN_BUFFER_H

#include <stdint.h>
#include <stdbool.h>
#include <time.h>
#include "config.h"
#include "framing.h"

#define UNKNOWN_BUFFER_CAPACITY         100
#define UNKNOWN_BUFFER_MAX_RAW_BYTES    64   // store at most the first 64 bytes of each frame

// Why a frame was captured. UNHANDLED (no handler matched) and
// UNDOCUMENTED_PAYLOAD (handler matched, but a field carried an undocumented
// value) are *not* errors — they are valid frames flagged for protocol
// research. The remaining reasons are framing/validation errors. The framing
// layer records every resync (including the per-byte BAD_* steps) so the
// offending bytes are visible on the Unknown Messages page.
typedef enum {
    UNKNOWN_REASON_UNHANDLED = 0,         // valid frame, no handler matched
    UNKNOWN_REASON_UNDOCUMENTED_PAYLOAD,  // handler matched, but a field value is undocumented
    UNKNOWN_REASON_BAD_FRAMING,           // decoder: too short / missing START/END (guards test-decode)
    UNKNOWN_REASON_RESYNC,                // framing: bytes discarded, for the entry's `resync` result
} unknown_reason_t;

typedef struct {
    uint16_t raw_len;      // actual frame length (may exceed UNKNOWN_BUFFER_MAX_RAW_BYTES)
    uint8_t  raw[UNKNOWN_BUFFER_MAX_RAW_BYTES];  // first bytes of the frame
    uint32_t hit_count;
    time_t   first_seen;   // UTC epoch seconds (0 if NTP not synced)
    time_t   last_seen;    // UTC epoch seconds (0 if NTP not synced)
    unknown_reason_t reason;  // why this frame was captured
    framing_result_t resync;  // the framing result, when reason is UNKNOWN_REASON_RESYNC
    bool     is_error;     // derived: true only for framing/validation reasons
} unknown_entry_t;

void unknown_buffer_init(void);

// Record a frame, tagged with why it was captured (see unknown_reason_t;
// resyncs go through unknown_buffer_record_resync).
void unknown_buffer_record(const uint8_t *data, int len, unknown_reason_t reason);

// Record the bytes a framing resync discarded, tagged with its result.
void unknown_buffer_record_resync(const uint8_t *data, int len, framing_result_t result);

// Why an entry was captured, as a short name: "unhandled", "undocumented",
// "bad_framing", or for a resync its framing result's name ("no_start",
// "header_checksum", ...; see framing_result_name, which may use `buf`).
const char *unknown_entry_reason(const unknown_entry_t *entry, char *buf, size_t buf_size);

void unknown_buffer_clear(void);

typedef struct {
    const unknown_entry_t *entries;
    int                   count;
} locked_unknown_buffer_t;

// Acquires the buffer mutex and returns a read-only pointer to the entry array.
// The caller MUST call unknown_buffer_unlock_after_read() when done.
locked_unknown_buffer_t unknown_buffer_lock_for_read(void);
void unknown_buffer_unlock_after_read(void);

#endif // UNKNOWN_BUFFER_H
