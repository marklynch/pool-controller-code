/**
 * Fuzz harness for the whole receive path: raw bus bytes through the framing
 * layer (framing.c) and every frame it accepts through the decoder.
 *
 * The input is the byte stream as it arrives off the UART. It is fed in
 * chunks, and each chunk handled exactly as tcp_bridge.c's bus task does:
 * appended to the reassembly buffer (which is cleared when a chunk doesn't
 * fit), then framing_process_next() called until it needs more data. Most
 * mutations break a checksum and are resynced past, which is what this
 * harness is for: the resync and length handling see every malformed
 * stream. fuzz_decoder.c reaches the handlers faster.
 */

#include <stddef.h>
#include <stdint.h>

#include "../main/framing.h"
#include "fuzz_common.h"

// The size of the chunks the input is fed in. A UART read returns whatever
// has arrived, so frames routinely straddle chunks; framing is tested for
// chunk-size invariance in test_framing.c, so one size is enough here.
#define CHUNK_SIZE 32

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    fuzz_reset();

    framing_buffer_t fb;
    framing_init(&fb);

    for (size_t pos = 0; pos < size; pos += CHUNK_SIZE) {
        int n = (int)(size - pos < CHUNK_SIZE ? size - pos : CHUNK_SIZE);
        if (!framing_add_bytes(&fb, data + pos, n)) {
            framing_discard(&fb, NULL, NULL);
            framing_add_bytes(&fb, data + pos, n);
        }

        uint8_t frame[BUS_MESSAGE_MAX_SIZE];
        int frame_len;
        framing_result_t result;
        while ((result = framing_process_next(&fb, frame, &frame_len)) != FRAMING_NEED_MORE_DATA) {
            if (result == FRAMING_FRAME_READY) {
                fuzz_decode(frame, frame_len);
            }
        }
    }
    return 0;
}
