#include "nec.h"

/* Pioneer's own remotes: average of 7 LIRC captures (CU-PD038/045/052/
 * 069/085/089/096), rounded. Textbook NEC is 9000,4500,560,560,1690,560. */
const nec_timing_t NEC_TIMING_DEFAULT = {8560, 4200, 570, 490, 1550, 570};

size_t nec_encode(const nec_timing_t *t, uint8_t addr, uint8_t cmd, uint16_t *out, size_t cap)
{
    if (cap < NEC_FRAME_LEN) return 0;
    const uint8_t bytes[4] = {addr, (uint8_t)~addr, cmd, (uint8_t)~cmd};
    size_t i = 0;
    out[i++] = t->hdr_mark;
    out[i++] = t->hdr_space;
    for (int b = 0; b < 4; b++) {
        for (int bit = 0; bit < 8; bit++) {
            out[i++] = t->bit_mark;
            out[i++] = (bytes[b] >> bit) & 1 ? t->one_space : t->zero_space;
        }
    }
    out[i++] = t->trail_mark;
    return i;
}

static bool in(uint16_t v, uint16_t lo, uint16_t hi)
{
    return v >= lo && v <= hi;
}

bool nec_decode(const uint16_t *d, size_t n, uint8_t *addr, uint8_t *cmd)
{
    if (n < 66) return false;
    if (!in(d[0], 7000, 10000) || !in(d[1], 3500, 5500)) return false;
    uint8_t bytes[4] = {0};
    for (int i = 0; i < 32; i++) {
        uint16_t mark = d[2 + 2 * i], space = d[3 + 2 * i];
        if (!in(mark, 300, 900)) return false;
        if (space < 1100) {
            /* zero */
        } else if (space <= 2300) {
            bytes[i / 8] |= 1 << (i % 8);
        } else {
            return false;
        }
    }
    if ((uint8_t)(bytes[0] ^ bytes[1]) != 0xFF || (uint8_t)(bytes[2] ^ bytes[3]) != 0xFF) return false;
    *addr = bytes[0];
    *cmd = bytes[2];
    return true;
}
