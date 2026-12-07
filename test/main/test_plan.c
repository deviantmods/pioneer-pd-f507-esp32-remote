#include <stdlib.h>
#include "unity.h"
#include "control.h"
#include "settings.h"

static settings_t *fresh(void)
{
    settings_t *s = malloc(sizeof *s);
    settings_defaults(s);
    return s;
}

TEST_CASE("plan_disc_only", "[plan]")
{
    settings_t *s = fresh();
    control_step_t st[CONTROL_MAX_STEPS];
    TEST_ASSERT_EQUAL(3, control_plan(s, 14, 0, 0, st, CONTROL_MAX_STEPS));
    TEST_ASSERT_EQUAL_HEX8(0x01, st[0].cmd);
    TEST_ASSERT_EQUAL(0, st[0].wait_ms);
    TEST_ASSERT_EQUAL_HEX8(0x04, st[1].cmd);
    TEST_ASSERT_EQUAL(150, st[1].wait_ms);
    TEST_ASSERT_EQUAL_HEX8(0x41, st[2].cmd); /* DISC SET */
    TEST_ASSERT_EQUAL_HEX8(0xA2, st[2].addr);
    free(s);
}

TEST_CASE("plan_track_only", "[plan]")
{
    settings_t *s = fresh();
    control_step_t st[CONTROL_MAX_STEPS];
    TEST_ASSERT_EQUAL(2, control_plan(s, 0, 7, 3, st, CONTROL_MAX_STEPS));
    TEST_ASSERT_EQUAL_HEX8(0x07, st[0].cmd);
    TEST_ASSERT_EQUAL(0, st[0].wait_ms);
    TEST_ASSERT_EQUAL_HEX8(0x40, st[1].cmd); /* TRACK SET */
    free(s);
}

TEST_CASE("plan_disc_and_track_waits_for_the_disc", "[plan]")
{
    settings_t *s = fresh();
    control_step_t st[CONTROL_MAX_STEPS];
    /* disc 5 not loaded (last_disc 3): 5 DISC_SET, wait 8000, 1 2 TRACK_SET */
    TEST_ASSERT_EQUAL(5, control_plan(s, 5, 12, 3, st, CONTROL_MAX_STEPS));
    TEST_ASSERT_EQUAL_HEX8(0x05, st[0].cmd);
    TEST_ASSERT_EQUAL_HEX8(0x41, st[1].cmd);
    TEST_ASSERT_EQUAL_HEX8(0x01, st[2].cmd);
    TEST_ASSERT_EQUAL(8000, st[2].wait_ms);
    TEST_ASSERT_EQUAL_HEX8(0x02, st[3].cmd);
    TEST_ASSERT_EQUAL(150, st[3].wait_ms);
    TEST_ASSERT_EQUAL_HEX8(0x40, st[4].cmd);
    free(s);
}

TEST_CASE("plan_disc_and_track_skips_disc_when_already_loaded", "[plan]")
{
    settings_t *s = fresh();
    control_step_t st[CONTROL_MAX_STEPS];
    TEST_ASSERT_EQUAL(2, control_plan(s, 5, 9, 5, st, CONTROL_MAX_STEPS));
    TEST_ASSERT_EQUAL_HEX8(0x09, st[0].cmd);
    TEST_ASSERT_EQUAL(0, st[0].wait_ms);
    TEST_ASSERT_EQUAL_HEX8(0x40, st[1].cmd);
    free(s);
}

TEST_CASE("plan_short_disc_load_still_respects_key_gap", "[plan]")
{
    settings_t *s = fresh();
    s->disc_load_ms = 0;
    control_step_t st[CONTROL_MAX_STEPS];
    TEST_ASSERT_EQUAL(4, control_plan(s, 5, 9, 0, st, CONTROL_MAX_STEPS));
    TEST_ASSERT_EQUAL(150, st[2].wait_ms);
    free(s);
}

TEST_CASE("plan_uses_overridden_codes", "[plan]")
{
    settings_t *s = fresh();
    s->override[CK_TRACK_SET] = (0xA2 << 8) | 0x55;
    control_step_t st[CONTROL_MAX_STEPS];
    TEST_ASSERT_EQUAL(2, control_plan(s, 0, 3, 0, st, CONTROL_MAX_STEPS));
    TEST_ASSERT_EQUAL_HEX8(0x55, st[1].cmd);
    free(s);
}

TEST_CASE("plan_rejects_out_of_range_and_small_cap", "[plan]")
{
    settings_t *s = fresh();
    control_step_t st[CONTROL_MAX_STEPS];
    TEST_ASSERT_EQUAL(-1, control_plan(s, 0, 100, 0, st, CONTROL_MAX_STEPS));
    TEST_ASSERT_EQUAL(-1, control_plan(s, 0, 0, 0, st, CONTROL_MAX_STEPS));
    TEST_ASSERT_EQUAL(-1, control_plan(s, 14, 12, 0, st, 3));
    free(s);
}
