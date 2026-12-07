#include <string.h>
#include "unity.h"
#include "logbuf.h"

TEST_CASE("logbuf_empty_reads_nothing", "[logbuf]")
{
    char out[16] = "x";
    TEST_ASSERT_EQUAL(ESP_OK, logbuf_init(16));
    TEST_ASSERT_EQUAL(0, logbuf_read(out, sizeof out));
    TEST_ASSERT_EQUAL_STRING("", out);
}

TEST_CASE("logbuf_keeps_writes_in_order", "[logbuf]")
{
    char out[32];
    TEST_ASSERT_EQUAL(ESP_OK, logbuf_init(16));
    logbuf_write("hello ", 6);
    logbuf_write("world", 5);
    TEST_ASSERT_EQUAL(11, logbuf_read(out, sizeof out));
    TEST_ASSERT_EQUAL_STRING("hello world", out);
}

TEST_CASE("logbuf_wraps_keeping_newest", "[logbuf]")
{
    char out[32];
    TEST_ASSERT_EQUAL(ESP_OK, logbuf_init(8));
    logbuf_write("abcde", 5);
    logbuf_write("fghij", 5);
    TEST_ASSERT_EQUAL(8, logbuf_read(out, sizeof out));
    TEST_ASSERT_EQUAL_STRING("cdefghij", out);
}

TEST_CASE("logbuf_single_write_longer_than_buffer", "[logbuf]")
{
    char out[32];
    TEST_ASSERT_EQUAL(ESP_OK, logbuf_init(8));
    logbuf_write("0123456789ABCDEF", 16);
    TEST_ASSERT_EQUAL(8, logbuf_read(out, sizeof out));
    TEST_ASSERT_EQUAL_STRING("89ABCDEF", out);
}

TEST_CASE("logbuf_read_into_small_buffer_gives_newest", "[logbuf]")
{
    char out[4];
    TEST_ASSERT_EQUAL(ESP_OK, logbuf_init(16));
    logbuf_write("abcdefgh", 8);
    TEST_ASSERT_EQUAL(3, logbuf_read(out, sizeof out));
    TEST_ASSERT_EQUAL_STRING("fgh", out);
}
