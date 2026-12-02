#include "unity.h"
#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_timer.h"
#include "nec.h"
#include "sr_line.h"
#include "test_util.h"

static uint16_t frame[NEC_FRAME_LEN];

TEST_CASE("sr_idle_level_high", "[sr]")
{
    test_line_init();
    TEST_ASSERT_TRUE(sr_line_level_high());
}

TEST_CASE("sr_loopback_play", "[sr]")
{
    test_line_init();
    test_drain_frames();
    nec_encode(&NEC_TIMING_DEFAULT, 0xA2, 0x17, frame, NEC_FRAME_LEN);
    TEST_ASSERT_EQUAL(ESP_OK, sr_line_send(frame, NEC_FRAME_LEN, 1, 25));
    sr_heard_t f;
    TEST_ASSERT_TRUE(sr_line_wait_frame(&f, 500));
    TEST_ASSERT_TRUE(f.is_nec);
    TEST_ASSERT_EQUAL_HEX8(0xA2, f.addr);
    TEST_ASSERT_EQUAL_HEX8(0x17, f.cmd);
}

TEST_CASE("sr_loopback_repeat_2", "[sr]")
{
    test_line_init();
    test_drain_frames();
    nec_encode(&NEC_TIMING_DEFAULT, 0xA2, 0x41, frame, NEC_FRAME_LEN);
    TEST_ASSERT_EQUAL(ESP_OK, sr_line_send(frame, NEC_FRAME_LEN, 2, 25));
    sr_heard_t f;
    TEST_ASSERT_TRUE(sr_line_wait_frame(&f, 500));
    TEST_ASSERT_EQUAL_HEX8(0x41, f.cmd);
    TEST_ASSERT_TRUE(sr_line_wait_frame(&f, 500));
    TEST_ASSERT_EQUAL_HEX8(0x41, f.cmd);
}

TEST_CASE("sr_last_heard_updates", "[sr]")
{
    test_line_init();
    nec_encode(&NEC_TIMING_DEFAULT, 0xA2, 0x16, frame, NEC_FRAME_LEN);
    TEST_ASSERT_EQUAL(ESP_OK, sr_line_send(frame, NEC_FRAME_LEN, 1, 25));
    vTaskDelay(pdMS_TO_TICKS(100));
    sr_heard_t f;
    sr_line_last_heard(&f);
    TEST_ASSERT_TRUE(f.valid);
    TEST_ASSERT_EQUAL_HEX8(0x16, f.cmd);
    test_drain_frames();
}

TEST_CASE("sr_send_times_out_when_line_low", "[sr]")
{
    test_line_init();
    gpio_set_pull_mode(4, GPIO_PULLDOWN_ONLY);
    vTaskDelay(pdMS_TO_TICKS(20));
    nec_encode(&NEC_TIMING_DEFAULT, 0xA2, 0x17, frame, NEC_FRAME_LEN);
    int64_t t0 = esp_timer_get_time();
    esp_err_t r = sr_line_send(frame, NEC_FRAME_LEN, 1, 25);
    int64_t ms = (esp_timer_get_time() - t0) / 1000;
    gpio_set_pull_mode(4, GPIO_PULLUP_ONLY);
    vTaskDelay(pdMS_TO_TICKS(100));
    test_drain_frames();
    TEST_ASSERT_EQUAL(ESP_ERR_TIMEOUT, r);
    TEST_ASSERT_INT_WITHIN(200, 1100, ms);
}

TEST_CASE("sr_ignores_own_tx", "[sr]")
{
    test_line_init();
    test_drain_frames();
    sr_line_set_ignore_own_tx(true);
    nec_encode(&NEC_TIMING_DEFAULT, 0xA2, 0x17, frame, NEC_FRAME_LEN);
    esp_err_t r = sr_line_send(frame, NEC_FRAME_LEN, 1, 25);
    sr_heard_t f;
    bool got = sr_line_wait_frame(&f, 300);
    sr_line_set_ignore_own_tx(false);
    TEST_ASSERT_EQUAL(ESP_OK, r);
    TEST_ASSERT_FALSE(got);
}
