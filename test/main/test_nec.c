#include <string.h>
#include "unity.h"
#include "nec.h"

TEST_CASE("nec_encode_pioneer_play", "[nec]")
{
    uint16_t d[NEC_FRAME_LEN];
    TEST_ASSERT_EQUAL(67, nec_encode(&NEC_TIMING_DEFAULT, 0xA2, 0x17, d, NEC_FRAME_LEN));
    /* default timing = Pioneer's own remotes (average of 7 LIRC captures) */
    TEST_ASSERT_EQUAL(8560, d[0]);
    TEST_ASSERT_EQUAL(4200, d[1]);
    /* 0xA2 = 1010 0010, LSB first: bit0 = 0, bit1 = 1 */
    TEST_ASSERT_EQUAL(570, d[2]);
    TEST_ASSERT_EQUAL(490, d[3]);
    TEST_ASSERT_EQUAL(570, d[4]);
    TEST_ASSERT_EQUAL(1550, d[5]);
    TEST_ASSERT_EQUAL(570, d[66]);
}

TEST_CASE("nec_encode_cap_too_small", "[nec]")
{
    uint16_t d[NEC_FRAME_LEN];
    TEST_ASSERT_EQUAL(0, nec_encode(&NEC_TIMING_DEFAULT, 0xA2, 0x17, d, 66));
}

TEST_CASE("nec_roundtrip_all_cmds", "[nec]")
{
    uint16_t d[NEC_FRAME_LEN];
    for (int cmd = 0; cmd < 256; cmd++) {
        uint8_t a = 0, c = 0;
        nec_encode(&NEC_TIMING_DEFAULT, 0xA2, (uint8_t)cmd, d, NEC_FRAME_LEN);
        TEST_ASSERT_TRUE(nec_decode(d, NEC_FRAME_LEN, &a, &c));
        TEST_ASSERT_EQUAL_HEX8(0xA2, a);
        TEST_ASSERT_EQUAL_HEX8(cmd, c);
    }
}

TEST_CASE("nec_decode_pioneer_fast_timing", "[nec]")
{
    const nec_timing_t fast = {8500, 4200, 650, 450, 1450, 650};
    uint16_t d[NEC_FRAME_LEN];
    uint8_t a = 0, c = 0;
    nec_encode(&fast, 0xA2, 0x41, d, NEC_FRAME_LEN);
    TEST_ASSERT_TRUE(nec_decode(d, NEC_FRAME_LEN, &a, &c));
    TEST_ASSERT_EQUAL_HEX8(0xA2, a);
    TEST_ASSERT_EQUAL_HEX8(0x41, c);
}

TEST_CASE("nec_decode_rejects_bad_inverse", "[nec]")
{
    uint16_t d[NEC_FRAME_LEN];
    uint8_t a, c;
    nec_encode(&NEC_TIMING_DEFAULT, 0xA2, 0x17, d, NEC_FRAME_LEN);
    /* ~cmd is bits 24..31; bit 24's space is at index 2 + 24*2 + 1 = 51 */
    d[51] = (d[51] == NEC_TIMING_DEFAULT.zero_space) ? NEC_TIMING_DEFAULT.one_space : NEC_TIMING_DEFAULT.zero_space;
    TEST_ASSERT_FALSE(nec_decode(d, NEC_FRAME_LEN, &a, &c));
}

TEST_CASE("nec_decode_rejects_short", "[nec]")
{
    uint16_t d[NEC_FRAME_LEN];
    uint8_t a, c;
    nec_encode(&NEC_TIMING_DEFAULT, 0xA2, 0x17, d, NEC_FRAME_LEN);
    TEST_ASSERT_FALSE(nec_decode(d, 40, &a, &c));
}

TEST_CASE("nec_decode_textbook_timing", "[nec]")
{
    const nec_timing_t textbook = {9000, 4500, 560, 560, 1690, 560};
    uint16_t d[NEC_FRAME_LEN];
    uint8_t a = 0, c = 0;
    nec_encode(&textbook, 0xA2, 0x17, d, NEC_FRAME_LEN);
    TEST_ASSERT_TRUE(nec_decode(d, NEC_FRAME_LEN, &a, &c));
    TEST_ASSERT_EQUAL_HEX8(0xA2, a);
    TEST_ASSERT_EQUAL_HEX8(0x17, c);
}
