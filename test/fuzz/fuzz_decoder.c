/**
 * Fuzz harness for message_decoder.c: every frame reaches a handler.
 *
 * The input is read as a sequence of frames, each laid out as on the bus.
 * Whatever the framing layer would reject is repaired rather than discarded,
 * so the fuzzer spends its time in the handlers instead of rediscovering
 * valid checksums: the start and end bytes are set, the frame type is forced
 * to "with data" (byte 5 bit 7 set) or "no data" (clear), LEN (byte 8) is
 * clamped to a length that fits, and both checksums are recomputed. A frame
 * taken from a real capture is already valid and passes unchanged, so the
 * samples in test/samples/ seed it directly.
 *
 * Frames in one input share decoder state, as on the device, so sequences
 * (a register read that configures a light zone, then a frame for that zone)
 * are explored too. fuzz_bus.c covers the framing layer itself.
 */

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "../main/framing.h"
#include "fuzz_common.h"

// Bounds the work per input, so a long input can't look like a hang
#define MAX_FRAMES_PER_INPUT 64

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    fuzz_reset();

    size_t pos = 0;
    for (int n = 0; n < MAX_FRAMES_PER_INPUT && size - pos >= FRAMING_NO_DATA_LEN; n++) {
        const uint8_t *in = data + pos;
        bool with_data = (in[5] & FRAMING_TYPE_WITH_DATA) != 0;

        size_t len = FRAMING_NO_DATA_LEN;
        if (with_data) {
            len = in[8];
            if (len < FRAMING_MIN_DATA_LEN) {
                len = FRAMING_MIN_DATA_LEN;
            }
            if (len > size - pos) {
                len = size - pos;
            }
            if (len < FRAMING_MIN_DATA_LEN) {
                break;
            }
        }

        uint8_t frame[UINT8_MAX];
        memcpy(frame, in, len);
        frame[0] = FRAMING_START_BYTE;
        frame[5] = with_data ? FRAMING_TYPE_WITH_DATA : FRAMING_TYPE_NO_DATA;
        frame[6] = 0x00;
        frame[8] = (uint8_t)len;
        uint8_t sum = 0;
        for (int i = 0; i < FRAMING_PAYLOAD_OFFSET - 1; i++) {
            sum += frame[i];
        }
        frame[FRAMING_PAYLOAD_OFFSET - 1] = sum;
        if (with_data) {
            sum = 0;
            for (size_t i = FRAMING_PAYLOAD_OFFSET; i < len - 2; i++) {
                sum += frame[i];
            }
            frame[len - 2] = sum;
        }
        frame[len - 1] = FRAMING_END_BYTE;

        fuzz_decode(frame, (int)len);
        pos += len;
    }
    return 0;
}
