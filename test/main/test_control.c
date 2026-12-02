#include "unity.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nec.h"
#include "settings.h"
#include "sr_line.h"
#include "control.h"
#include "test_util.h"

static void test_control_init(void)
{
    static bool done;
    if (done) return;
    TEST_ASSERT_EQUAL(ESP_OK, settings_init());
    test_line_init();
    TEST_ASSERT_EQUAL(ESP_OK, control_init());
    done = true;
}

/* Collect distinct consecutive commands heard within window_ms. */
static int heard_cmds(uint8_t *out, int cap, uint32_t window_ms)
{
    int n = 0;
    sr_heard_t f;
    while (sr_line_wait_frame(&f, window_ms)) {
        if (!f.is_nec) continue;
        if (n > 0 && out[n - 1] == f.cmd) continue; /* repeat of same key */
        if (n < cap) out[n++] = f.cmd;
    }
    return n;
}

static void wait_idle(void)
{
    for (int i = 0; i < 60; i++) {
        if (control_key(CK_COUNT) != ESP_ERR_INVALID_STATE) break; /* probe: invalid key -> INVALID_ARG when idle */
        vTaskDelay(pdMS_TO_TICKS(50));
    }
    test_drain_frames();
}

TEST_CASE("control_disc_14_sequence", "[control]")
{
    test_control_init();
    wait_idle();
    TEST_ASSERT_EQUAL(ESP_OK, control_disc(14));
    uint8_t c[8];
    int n = heard_cmds(c, 8, 600);
    TEST_ASSERT_EQUAL(3, n);
    TEST_ASSERT_EQUAL_HEX8(0x01, c[0]);
    TEST_ASSERT_EQUAL_HEX8(0x04, c[1]);
    TEST_ASSERT_EQUAL_HEX8(0x41, c[2]);
    TEST_ASSERT_EQUAL(14, control_last_disc());
    TEST_ASSERT_EQUAL(ESP_OK, control_last_result());
}

TEST_CASE("control_rejects_while_busy", "[control]")
{
    test_control_init();
    wait_idle();
    TEST_ASSERT_EQUAL(ESP_OK, control_disc(3));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_STATE, control_disc(5));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_STATE, control_key(CK_NEXT));
    vTaskDelay(pdMS_TO_TICKS(2000));
    TEST_ASSERT_EQUAL(3, control_last_disc());
    test_drain_frames();
}

TEST_CASE("control_disc_out_of_range", "[control]")
{
    test_control_init();
    wait_idle();
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, control_disc(0));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, control_disc(26));
}

TEST_CASE("control_tracks_heard_disc", "[control]")
{
    static uint16_t fr[NEC_FRAME_LEN];
    test_control_init();
    wait_idle();
    nec_encode(&NEC_TIMING_DEFAULT, 0xA2, 0x09, fr, NEC_FRAME_LEN);
    TEST_ASSERT_EQUAL(ESP_OK, sr_line_send(fr, NEC_FRAME_LEN, 1, 25));
    vTaskDelay(pdMS_TO_TICKS(100));
    nec_encode(&NEC_TIMING_DEFAULT, 0xA2, 0x41, fr, NEC_FRAME_LEN);
    TEST_ASSERT_EQUAL(ESP_OK, sr_line_send(fr, NEC_FRAME_LEN, 1, 25));
    vTaskDelay(pdMS_TO_TICKS(500));
    TEST_ASSERT_EQUAL(9, control_last_disc());
    test_drain_frames();
}

TEST_CASE("control_override_used", "[control]")
{
    test_control_init();
    wait_idle();
    settings_t *s = settings_lock();
    s->override[CK_PLAY] = (0xA2 << 8) | 0x55;
    settings_unlock(false);
    TEST_ASSERT_EQUAL(ESP_OK, control_key(CK_PLAY));
    uint8_t c[4];
    int n = heard_cmds(c, 4, 500);
    s = settings_lock();
    s->override[CK_PLAY] = OVERRIDE_NONE;
    settings_unlock(false);
    TEST_ASSERT_EQUAL(1, n);
    TEST_ASSERT_EQUAL_HEX8(0x55, c[0]);
}

TEST_CASE("control_raw_sends", "[control]")
{
    test_control_init();
    wait_idle();
    TEST_ASSERT_EQUAL(ESP_OK, control_raw(0xA2, 0x77));
    sr_heard_t f;
    TEST_ASSERT_TRUE(sr_line_wait_frame(&f, 500));
    TEST_ASSERT_EQUAL_HEX8(0xA2, f.addr);
    TEST_ASSERT_EQUAL_HEX8(0x77, f.cmd);
    test_drain_frames();
}

TEST_CASE("control_busy_reflects_job", "[control]")
{
    test_control_init();
    wait_idle();
    TEST_ASSERT_FALSE(control_busy());
    TEST_ASSERT_EQUAL(ESP_OK, control_disc(12));
    TEST_ASSERT_TRUE(control_busy());
    vTaskDelay(pdMS_TO_TICKS(2000));
    TEST_ASSERT_FALSE(control_busy());
    test_drain_frames();
}
