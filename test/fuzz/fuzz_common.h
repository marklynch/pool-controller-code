#ifndef FUZZ_COMMON_H
#define FUZZ_COMMON_H

#include <stdint.h>

// Shared by the fuzz harnesses (see docs/testing.md, "Fuzzing").

// Start each input from a clean slate: zeroed pool state, empty NVS and an
// unlearned filter pump type, so a finding reproduces from its input file
// alone. Frames within one input do share state, as on the device.
void fuzz_reset(void);

// Decode one frame the framing layer would accept. The frame is copied into
// a heap buffer of exactly `len` bytes first: the bridge decodes from a
// larger stack buffer, where a read past the frame's end would land in
// unused bytes and go unnoticed, while past an exact-size allocation
// AddressSanitizer reports it.
void fuzz_decode(const uint8_t *frame, int len);

#endif
