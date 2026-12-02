#pragma once
/* NEC-style frame encode/decode for the Pioneer SR line (no carrier).
 * Durations are microseconds, alternating mark, space, mark, ... starting
 * with a mark. Bytes are sent LSB-first: addr, ~addr, cmd, ~cmd. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint16_t hdr_mark, hdr_space, bit_mark, zero_space, one_space, trail_mark;
} nec_timing_t;

extern const nec_timing_t NEC_TIMING_DEFAULT; /* 8560,4200,570,490,1550,570 (Pioneer remotes) */

#define NEC_FRAME_LEN 67 /* 2 header + 64 bit durations + 1 trail mark */

/* Returns NEC_FRAME_LEN, or 0 if cap < NEC_FRAME_LEN. */
size_t nec_encode(const nec_timing_t *t, uint8_t addr, uint8_t cmd, uint16_t *out, size_t cap);

/* Tolerant decode. Needs n >= 66. False unless both inverse bytes check. */
bool nec_decode(const uint16_t *d, size_t n, uint8_t *addr, uint8_t *cmd);
