#include <stdbool.h>
#include "unity.h"
#include "sr_line.h"
#include "test_util.h"

void test_line_init(void)
{
    static bool done;
    if (done) return;
    sr_line_config_t cfg = {.gpio = 4, .ignore_own_tx = false, .internal_pullup = true};
    TEST_ASSERT_EQUAL(ESP_OK, sr_line_init(&cfg));
    done = true;
}

void test_drain_frames(void)
{
    sr_heard_t f;
    while (sr_line_wait_frame(&f, 50)) {
    }
}

void test_line_reinit_default(void)
{
    TEST_ASSERT_EQUAL(ESP_OK, sr_line_deinit());
    sr_line_config_t cfg = {.gpio = 4, .ignore_own_tx = false, .internal_pullup = true};
    TEST_ASSERT_EQUAL(ESP_OK, sr_line_init(&cfg));
}
