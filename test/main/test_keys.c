#include "unity.h"
#include "keys.h"

TEST_CASE("keys_default_cmds", "[keys]")
{
    TEST_ASSERT_EQUAL_HEX8(0x17, key_default_cmd(CK_PLAY));
    TEST_ASSERT_EQUAL_HEX8(0x16, key_default_cmd(CK_STOP));
    TEST_ASSERT_EQUAL_HEX8(0x18, key_default_cmd(CK_PAUSE));
    TEST_ASSERT_EQUAL_HEX8(0x10, key_default_cmd(CK_NEXT));
    TEST_ASSERT_EQUAL_HEX8(0x11, key_default_cmd(CK_PREV));
    TEST_ASSERT_EQUAL_HEX8(0x41, key_default_cmd(CK_DISC_SET));
    TEST_ASSERT_EQUAL_HEX8(0x07, key_default_cmd(CK_7));
    TEST_ASSERT_EQUAL_HEX8(0x40, key_default_cmd(CK_TRACK_SET));
    TEST_ASSERT_EQUAL_HEX8(0x1C, key_default_cmd(CK_POWER));
    TEST_ASSERT_EQUAL_HEX8(0x1D, key_default_cmd(CK_DISC_PLUS));
}

TEST_CASE("keys_name_roundtrip", "[keys]")
{
    for (int k = 0; k < CK_COUNT; k++) {
        key_id_t out = CK_COUNT;
        TEST_ASSERT_TRUE(key_from_name(key_name((key_id_t)k), &out));
        TEST_ASSERT_EQUAL(k, out);
    }
    key_id_t out;
    TEST_ASSERT_FALSE(key_from_name("BOGUS", &out));
    TEST_ASSERT_EQUAL_STRING("DISC_SET", key_name(CK_DISC_SET));
    TEST_ASSERT_EQUAL_STRING("0", key_name(CK_0));
}

TEST_CASE("template_default_slot_14", "[keys]")
{
    key_id_t k[8];
    TEST_ASSERT_EQUAL(3, template_expand("{digits} DISC_SET", 14, k, 8));
    TEST_ASSERT_EQUAL(CK_1, k[0]);
    TEST_ASSERT_EQUAL(CK_4, k[1]);
    TEST_ASSERT_EQUAL(CK_DISC_SET, k[2]);
}

TEST_CASE("template_slot_7_with_play", "[keys]")
{
    key_id_t k[8];
    TEST_ASSERT_EQUAL(3, template_expand("{digits} DISC_SET PLAY", 7, k, 8));
    TEST_ASSERT_EQUAL(CK_7, k[0]);
    TEST_ASSERT_EQUAL(CK_DISC_SET, k[1]);
    TEST_ASSERT_EQUAL(CK_PLAY, k[2]);
}

TEST_CASE("template_extra_spaces", "[keys]")
{
    key_id_t k[8];
    TEST_ASSERT_EQUAL(3, template_expand("  {digits}   DISC_SET ", 14, k, 8));
    TEST_ASSERT_EQUAL(CK_1, k[0]);
    TEST_ASSERT_EQUAL(CK_4, k[1]);
    TEST_ASSERT_EQUAL(CK_DISC_SET, k[2]);
}

TEST_CASE("template_rejects", "[keys]")
{
    key_id_t k[8];
    TEST_ASSERT_EQUAL(-1, template_expand("{digits} NOPE", 5, k, 8));
    TEST_ASSERT_EQUAL(-1, template_expand("{digits} DISC_SET", 0, k, 8));
    TEST_ASSERT_EQUAL(-1, template_expand("{digits} DISC_SET", 100, k, 8));
    TEST_ASSERT_EQUAL(-1, template_expand("{digits} DISC_SET", 14, k, 2));
}
