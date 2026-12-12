#include "fuzz_common.h"

#include <stdlib.h>
#include <string.h>

#include "../main/filter_pump_type.h"
#include "../main/message_decoder.h"
#include "../main/pool_state.h"
#include "log_capture.h"
#include "nvs.h"

static pool_state_t              s_state;
static message_decoder_context_t s_ctx;
static int                       s_dummy_mutex;

void fuzz_reset(void)
{
    memset(&s_state, 0, sizeof s_state);
    s_ctx.pool_state  = &s_state;
    s_ctx.state_mutex = (SemaphoreHandle_t)&s_dummy_mutex;
    s_ctx.enable_mqtt = false;
    // Capture the log rather than print it: every line is still formatted
    // (so a bad format argument is still caught), without the cost of
    // writing it out thousands of times a second. Set before
    // filter_pump_type_init(), which logs too.
    log_capture_enabled = true;
    log_capture_reset();
    nvs_stub_reset();
    filter_pump_type_init();
}

void fuzz_decode(const uint8_t *frame, int len)
{
    uint8_t *copy = malloc((size_t)len);
    if (!copy) {
        abort();
    }
    memcpy(copy, frame, (size_t)len);
    // Reset per frame so the capture buffer never fills, at which point
    // later lines would stop being formatted into it.
    log_capture_reset();
    (void)decode_message(copy, len, &s_ctx);
    free(copy);
}
