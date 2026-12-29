#include "framing.h"
#include "esp_log.h"
#include <string.h>
#include <stdio.h>

static const char *TAG = "BUS_FRAMING";

// Header validation only ever inspects bytes 0-9 (see layout in framing.h);
// cap early-failure captures to that window rather than the whole remaining
// buffer. Otherwise the captured bytes (and length) vary with how much
// trailing valid data happens to be queued, which both pollutes the
// unknown-message diagnostics with unrelated trailing frames and defeats
// dedup in unknown_buffer_record (which keys on reason + len + raw bytes).
#define FRAMING_HEADER_CAPTURE_LEN 10

// Bytes shown in a resync log line
#define FRAMING_DUMP_MAX_BYTES 32
#define FRAMING_DUMP_STR_SIZE  (FRAMING_DUMP_MAX_BYTES * FRAMING_HEX_CHARS_PER_BYTE + 1)

// Format the first `len` bytes of `fb`, up to FRAMING_DUMP_MAX_BYTES, as
// space-separated hex with secret bytes as "**". Does not append a truncation
// marker - callers add their own suffix to the log line.
static void framing_format_dump(const framing_buffer_t *fb, int len, char hex_str[FRAMING_DUMP_STR_SIZE])
{
    int dump_len = MIN(len, FRAMING_DUMP_MAX_BYTES);
    hex_str[0] = '\0';
    for (int i = 0; i < dump_len; i++) {
        char *out = &hex_str[i * FRAMING_HEX_CHARS_PER_BYTE];
        if (fb->secret[i]) {
            strcpy(out, "** ");
        } else {
            snprintf(out, FRAMING_HEX_CHARS_PER_BYTE + 1, "%02X ", fb->buffer[i]);
        }
    }
}

// Copy the first `len` bytes of `fb` for diagnostics, secret bytes redacted
static void framing_copy_redacted(const framing_buffer_t *fb, int len, uint8_t *out_frame, int *out_len)
{
    if (out_frame) {
        for (int i = 0; i < len; i++) {
            out_frame[i] = fb->secret[i] ? FRAMING_REDACTED_BYTE : fb->buffer[i];
        }
    }
    if (out_len) {
        *out_len = len;
    }
}

// Remove the first `n` bytes of `fb`
static void framing_drop(framing_buffer_t *fb, int n)
{
    fb->len -= n;
    memmove(fb->buffer, &fb->buffer[n], fb->len * sizeof(fb->buffer[0]));
    memmove(fb->secret, &fb->secret[n], fb->len * sizeof(fb->secret[0]));
}

// Track the byte stream and return whether `byte`, the next one received, is
// part of a secret value (see FRAMING_SECRET_MATCH_LEN in framing.h)
static bool framing_track_secret(framing_buffer_t *fb, uint8_t byte)
{
    uint8_t *recent = fb->recent;
    bool secret = false;

    // The secret runs until the next frame starts. The END byte alone doesn't
    // stop it, as a damaged value byte can look like one.
    if (fb->secret_left > 0) {
        if (byte == FRAMING_START_BYTE && recent[FRAMING_SECRET_MATCH_LEN - 1] == FRAMING_END_BYTE) {
            fb->secret_left = 0;
        } else {
            fb->secret_left--;
            secret = byte != FRAMING_END_BYTE;
        }
    }

    memmove(recent, &recent[1], FRAMING_SECRET_MATCH_LEN - 1);
    recent[FRAMING_SECRET_MATCH_LEN - 1] = byte;

    int matches = (recent[0] == FRAMING_CMD_REGISTER_WRITE) +
                  (recent[3] == FRAMING_SECRET_REG_ID) +
                  (recent[4] == FRAMING_SECRET_SLOT);
    if (fb->secret_left == 0 && matches >= 2) {
        fb->secret_left = FRAMING_SECRET_MAX_LEN;
    }
    return secret;
}

// Capture `capture_len` bytes from the front of `fb` into out_frame/out_len
// for diagnostics, then resync by discarding a single byte and shifting the
// rest of the buffer down. The per-byte memmove is O(n), so draining a full
// garbage buffer one byte at a time is O(n^2) - acceptable only because
// BUS_MESSAGE_MAX_SIZE is small (256B).
static void framing_resync_one_byte(framing_buffer_t *fb, uint8_t *out_frame, int *out_len, int capture_len)
{
    framing_copy_redacted(fb, capture_len, out_frame, out_len);
    framing_drop(fb, 1);
}

static const char *const FRAMING_RESULT_NAMES[FRAMING_RESULT_COUNT] = {
    [FRAMING_NEED_MORE_DATA]      = "need_more_data",
    [FRAMING_NO_START_BYTE]       = "no_start",
    [FRAMING_BAD_HEADER_CHECKSUM] = "header_checksum",
    [FRAMING_BAD_FRAME_TYPE]      = "bad_frame_type",
    [FRAMING_BAD_LENGTH]          = "bad_length",
    [FRAMING_BAD_END_BYTE]        = "bad_end",
    [FRAMING_BAD_DATA_CHECKSUM]   = "data_checksum",
    [FRAMING_FRAME_READY]         = "frame_ready",
    [FRAMING_BUFFER_OVERFLOW]     = "buffer_overflow",
};

const char *framing_result_name(framing_result_t result, char *buf, size_t buf_size)
{
    if ((unsigned)result < FRAMING_RESULT_COUNT && FRAMING_RESULT_NAMES[result]) {
        return FRAMING_RESULT_NAMES[result];
    }
    snprintf(buf, buf_size, "result_%d", (int)result);
    return buf;
}

framing_packet_type_t framing_classify_packet(uint8_t frame_type_hi, uint8_t frame_type_lo)
{
    if (frame_type_hi == FRAMING_TYPE_WITH_DATA && frame_type_lo == 0x00) {
        return FRAME_WITH_DATA;
    }
    if (frame_type_hi == FRAMING_TYPE_NO_DATA && frame_type_lo == 0x00) {
        return FRAME_NO_DATA;
    }
    return FRAME_INVALID;
}

static bool is_secret_frame(const uint8_t *frame, int len)
{
    // Header + register + slot + at least one value byte + data checksum + END
    return len > FRAMING_SECRET_VALUE_OFFSET + 2 &&
           framing_classify_packet(frame[5], frame[6]) == FRAME_WITH_DATA &&
           frame[7] == FRAMING_CMD_REGISTER_WRITE &&
           frame[FRAMING_PAYLOAD_OFFSET] == FRAMING_SECRET_REG_ID &&
           frame[FRAMING_PAYLOAD_OFFSET + 1] == FRAMING_SECRET_SLOT;
}

int framing_format_hex(const uint8_t *frame, int len, char *out, size_t out_size)
{
    return framing_format_hex_prefix(frame, len, len, out, out_size);
}

int framing_format_hex_prefix(const uint8_t *frame, int frame_len, int n,
                              char *out, size_t out_size)
{
    if (out_size == 0) {
        return 0;
    }

    // The value runs up to the data checksum (frame_len - 2), which is left
    // visible. With no value byte among the n there is nothing to mask, and
    // the bytes the check reads may not be there.
    bool secret = n > FRAMING_SECRET_VALUE_OFFSET && is_secret_frame(frame, frame_len);
    size_t pos = 0;
    for (int i = 0; i < n && pos + FRAMING_HEX_CHARS_PER_BYTE < out_size; i++) {
        if (secret && i >= FRAMING_SECRET_VALUE_OFFSET && i < frame_len - 2) {
            memcpy(&out[pos], "** ", FRAMING_HEX_CHARS_PER_BYTE);
        } else {
            snprintf(&out[pos], out_size - pos, "%02X ", frame[i]);
        }
        pos += FRAMING_HEX_CHARS_PER_BYTE;
    }
    out[pos] = '\0';
    return (int)pos;
}

int framing_build(uint16_t dst, uint8_t cmd, const uint8_t *payload, int n,
                  uint8_t *out, size_t out_size)
{
    bool with_data = payload != NULL;
    if (with_data && n < 0) {
        return -1;
    }
    int len = with_data ? FRAMING_MIN_DATA_LEN + n : FRAMING_NO_DATA_LEN;
    if (len > UINT8_MAX || len > (int)out_size) {
        return -1;
    }

    out[0] = FRAMING_START_BYTE;
    out[1] = ADDR_HI(ADDR_SELF);
    out[2] = ADDR_LO(ADDR_SELF);
    out[3] = ADDR_HI(dst);
    out[4] = ADDR_LO(dst);
    out[5] = with_data ? FRAMING_TYPE_WITH_DATA : FRAMING_TYPE_NO_DATA;
    out[6] = 0x00;
    out[7] = cmd;
    out[8] = (uint8_t)len;
    uint8_t sum = 0;
    for (int i = 0; i < FRAMING_PAYLOAD_OFFSET - 1; i++) {
        sum += out[i];
    }
    out[FRAMING_PAYLOAD_OFFSET - 1] = sum;

    if (with_data) {
        memcpy(&out[FRAMING_PAYLOAD_OFFSET], payload, n);
        sum = 0;
        for (int i = 0; i < n; i++) {
            sum += payload[i];
        }
        out[len - 2] = sum;
    }
    out[len - 1] = FRAMING_END_BYTE;
    return len;
}

void framing_init(framing_buffer_t *fb)
{
    if (fb) {
        memset(fb, 0, sizeof(*fb));
    }
}

void framing_discard(framing_buffer_t *fb, uint8_t *out_frame, int *out_len)
{
    framing_copy_redacted(fb, fb->len, out_frame, out_len);
    fb->len = 0;
}

bool framing_add_bytes(framing_buffer_t *fb, const uint8_t *data, int len)
{
    if (!fb || !data || len <= 0) {
        return false;
    }
    if (fb->len + len > BUS_MESSAGE_MAX_SIZE) {
        return false;
    }
    for (int i = 0; i < len; i++) {
        fb->secret[fb->len] = framing_track_secret(fb, data[i]);
        fb->buffer[fb->len++] = data[i];
    }
    return true;
}

framing_result_t framing_process_next(framing_buffer_t *fb, uint8_t *out_frame, int *out_len)
{
    if (!fb) {
        return FRAMING_NEED_MORE_DATA;
    }

    // Need at least minimum message: START + SRC + DST + FRAME_TYPE + CMD + LEN + HCHK + END = 11 bytes
    // (the smallest valid frame has zero payload bytes and no separate data
    // checksum byte - see the FRAMING_NO_DATA_LEN case below)
    if (fb->len < FRAMING_NO_DATA_LEN) {
        return FRAMING_NEED_MORE_DATA;
    }

    // Find start byte
    int start_idx = -1;
    for (int i = 0; i < fb->len; i++) {
        if (fb->buffer[i] == FRAMING_START_BYTE) {
            start_idx = i;
            break;
        }
    }

    // No start byte found - discard everything
    if (start_idx == -1) {
        char hex_str[FRAMING_DUMP_STR_SIZE];
        framing_format_dump(fb, fb->len, hex_str);
        ESP_LOGW(TAG, "No start byte in buffer, discarding %d bytes: %s%s",
                 fb->len, hex_str, fb->len > FRAMING_DUMP_MAX_BYTES ? "..." : "");
        // Hand the discarded bytes back so the caller can capture them.
        framing_discard(fb, out_frame, out_len);
        return FRAMING_NO_START_BYTE;
    }

    // Discard bytes before start. This happens silently with respect to the
    // resync counters/unknown buffer (those only track the byte-stepped BAD_*
    // resyncs and the no-start-at-all case) - log it so a multi-byte jump like
    // this is still visible somewhere.
    if (start_idx > 0) {
        char hex_str[FRAMING_DUMP_STR_SIZE];
        framing_format_dump(fb, start_idx, hex_str);
        ESP_LOGW(TAG, "Discarding %d byte(s) before next start byte: %s%s",
                 start_idx, hex_str, start_idx > FRAMING_DUMP_MAX_BYTES ? "..." : "");
        framing_drop(fb, start_idx);
    }

    // Check we have enough for header validation (10 bytes: 0..9)
    if (fb->len < 10) {
        return FRAMING_NEED_MORE_DATA;
    }

    // Validate header checksum: byte 9 must be sum(bytes 0-8) & 0xFF
    // We test checksum first, and only then the other header bytes - this way,
    // a bad length will only survive if the checksum is coincidentally correct.
    uint8_t expected_hchk = 0;
    for (int i = 0; i < 9; i++) {
        expected_hchk += fb->buffer[i];
    }
    if (fb->buffer[9] != expected_hchk) {
        char hex_str[FRAMING_DUMP_STR_SIZE];
        framing_format_dump(fb, fb->len, hex_str);
        ESP_LOGW(TAG, "Invalid header checksum: calculated %02X, got %02X, data: %s%s, resyncing by 1 byte",
                 expected_hchk, fb->buffer[9], hex_str, fb->len > FRAMING_DUMP_MAX_BYTES ? "..." : "");
        framing_resync_one_byte(fb, out_frame, out_len, MIN(fb->len, FRAMING_HEADER_CAPTURE_LEN));
        return FRAMING_BAD_HEADER_CHECKSUM;
    }

    // Validate frame type bytes (positions 5-6) and classify the packet type
    framing_packet_type_t packet_type = framing_classify_packet(fb->buffer[5], fb->buffer[6]);
    if (packet_type == FRAME_INVALID) {
        ESP_LOGW(TAG, "Invalid frame type bytes: %02X %02X (expected 80 00 or 00 00), resyncing by 1 byte",
                 fb->buffer[5], fb->buffer[6]);
        framing_resync_one_byte(fb, out_frame, out_len, MIN(fb->len, FRAMING_HEADER_CAPTURE_LEN));
        return FRAMING_BAD_FRAME_TYPE;
    }

    // Read length from byte 8. Frames with no data are always exactly 11
    // bytes (header + END, no payload, no data checksum); frames with data
    // are always at least 12 (header + data-checksum byte + END, plus any
    // payload).
    int msg_len = fb->buffer[8];
    if (packet_type == FRAME_NO_DATA) {
        if (msg_len != FRAMING_NO_DATA_LEN) {
            ESP_LOGW(TAG, "Invalid length field for frame with no data: 0x%02X (%d), expected 0x0B (11), resyncing by 1 byte",
                     msg_len, msg_len);
            framing_resync_one_byte(fb, out_frame, out_len, MIN(fb->len, FRAMING_HEADER_CAPTURE_LEN));
            return FRAMING_BAD_LENGTH;
        }
    } else {
        if (msg_len < FRAMING_MIN_DATA_LEN || msg_len > BUS_MESSAGE_MAX_SIZE) {
            ESP_LOGW(TAG, "Invalid length field for frame with data: 0x%02X (%d), expected >= 0x0C (12), resyncing by 1 byte",
                     msg_len, msg_len);
            framing_resync_one_byte(fb, out_frame, out_len, MIN(fb->len, FRAMING_HEADER_CAPTURE_LEN));
            return FRAMING_BAD_LENGTH;
        }
    }

    // Check if we have received the full message yet
    if (fb->len < msg_len) {
        return FRAMING_NEED_MORE_DATA;
    }

    // Verify end byte (0x03)
    if (fb->buffer[msg_len - 1] != FRAMING_END_BYTE) {
        ESP_LOGW(TAG, "Invalid end byte (expected 03, got %02X) at length %d, resyncing by 1 byte",
                 fb->buffer[msg_len - 1], msg_len);
        framing_resync_one_byte(fb, out_frame, out_len, msg_len);
        return FRAMING_BAD_END_BYTE;
    }

    // Verify data checksum: sum(bytes 10..msg_len-3) & 0xFF.
    // Frames with no data have no data-checksum byte at all (see above), so
    // there's nothing to verify for them.
    if (packet_type == FRAME_WITH_DATA) {
        uint32_t data_sum = 0;
        for (int i = 10; i < msg_len - 2; i++) {
            data_sum += fb->buffer[i];
        }
        uint8_t calculated_dchk = data_sum & 0xFF;
        if (fb->buffer[msg_len - 2] != calculated_dchk) {
            ESP_LOGW(TAG, "Invalid data checksum: calculated %02X, got %02X, resyncing by 1 byte",
                     calculated_dchk, fb->buffer[msg_len - 2]);
            framing_resync_one_byte(fb, out_frame, out_len, msg_len);
            return FRAMING_BAD_DATA_CHECKSUM;
        }
    }

    // Valid frame — copy out before consuming from buffer
    if (out_frame) {
        memcpy(out_frame, fb->buffer, msg_len);
    }
    if (out_len) {
        *out_len = msg_len;
    }

    // Remove processed message from buffer
    framing_drop(fb, msg_len);

    return FRAMING_FRAME_READY;
}
