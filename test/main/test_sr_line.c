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

/* ---- NPN transistor (send-only, inverted) mode ---- */
#include "driver/rmt_rx.h"
#include "freertos/queue.h"

static QueueHandle_t s_cap_q;

static bool cap_done(rmt_channel_handle_t ch, const rmt_rx_done_event_data_t *e, void *ctx)
{
    BaseType_t w = pdFALSE;
    size_t n = e->num_symbols;
    xQueueSendFromISR(s_cap_q, &n, &w);
    return w == pdTRUE;
}

TEST_CASE("sr_npn_mode_inverts_and_is_send_only", "[sr]")
{
    test_line_init();
    TEST_ASSERT_EQUAL(ESP_OK, sr_line_deinit());
    sr_line_config_t npn = {.gpio = 4, .driver = SR_DRIVER_NPN};
    TEST_ASSERT_EQUAL(ESP_OK, sr_line_init(&npn));
    TEST_ASSERT_FALSE(sr_line_can_listen());

    /* idle: pin driven LOW (transistor off -> line released) */
    gpio_input_enable(4);
    vTaskDelay(pdMS_TO_TICKS(10));
    int idle_level = gpio_get_level(4);

    /* capture what the pin does while sending, with a test-only RX channel */
    static rmt_symbol_word_t buf[64];
    rmt_channel_handle_t rx = NULL;
    rmt_rx_channel_config_t rc = {.gpio_num = 4, .clk_src = RMT_CLK_SRC_DEFAULT,
                                  .resolution_hz = 1000000, .mem_block_symbols = 64};
    TEST_ASSERT_EQUAL(ESP_OK, rmt_new_rx_channel(&rc, &rx));
    s_cap_q = xQueueCreate(2, sizeof(size_t));
    rmt_rx_event_callbacks_t cbs = {.on_recv_done = cap_done};
    esp_err_t e_cb = rmt_rx_register_event_callbacks(rx, &cbs, NULL);
    esp_err_t e_en = rmt_enable(rx);
    rmt_receive_config_t rcfg = {.signal_range_min_ns = 1000, .signal_range_max_ns = 20000000};
    esp_err_t e_rx = rmt_receive(rx, buf, sizeof buf, &rcfg);

    nec_encode(&NEC_TIMING_DEFAULT, 0xA2, 0x17, frame, NEC_FRAME_LEN);
    int64_t t0 = esp_timer_get_time();
    esp_err_t r = sr_line_send(frame, NEC_FRAME_LEN, 1, 25);
    int64_t ms = (esp_timer_get_time() - t0) / 1000;
    size_t ns = 0;
    bool got = xQueueReceive(s_cap_q, &ns, pdMS_TO_TICKS(300)) == pdTRUE;
    sr_heard_t f;
    bool heard = sr_line_wait_frame(&f, 100);

    rmt_disable(rx);
    rmt_del_channel(rx);
    vQueueDelete(s_cap_q);
    test_line_reinit_default();

    TEST_ASSERT_EQUAL(ESP_OK, e_cb);
    TEST_ASSERT_EQUAL(ESP_OK, e_en);
    TEST_ASSERT_EQUAL(ESP_OK, e_rx);
    TEST_ASSERT_EQUAL(0, idle_level);
    TEST_ASSERT_EQUAL(ESP_OK, r);
    TEST_ASSERT_LESS_THAN(200, ms); /* no listen-before-talk wait */
    TEST_ASSERT_TRUE(got);
    TEST_ASSERT_GREATER_OR_EQUAL(33, ns);
    TEST_ASSERT_EQUAL(1, buf[0].level0); /* header mark drives the pin HIGH */
    TEST_ASSERT_INT_WITHIN(300, NEC_TIMING_DEFAULT.hdr_mark, buf[0].duration0);
    TEST_ASSERT_EQUAL(0, buf[0].level1);
    TEST_ASSERT_INT_WITHIN(300, NEC_TIMING_DEFAULT.hdr_space, buf[0].duration1);
    TEST_ASSERT_FALSE(heard); /* send-only: nothing is ever heard */
}

TEST_CASE("sr_default_mode_still_works_after_reinit", "[sr]")
{
    test_line_init();
    test_drain_frames();
    nec_encode(&NEC_TIMING_DEFAULT, 0xA2, 0x18, frame, NEC_FRAME_LEN);
    TEST_ASSERT_EQUAL(ESP_OK, sr_line_send(frame, NEC_FRAME_LEN, 1, 25));
    sr_heard_t f;
    TEST_ASSERT_TRUE(sr_line_wait_frame(&f, 500));
    TEST_ASSERT_EQUAL_HEX8(0x18, f.cmd);
    TEST_ASSERT_TRUE(sr_line_can_listen());
    test_drain_frames();
}
