#include <stdio.h>
#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "unity.h"

/* Tests tagged [hw] loop the signal back through GPIO 4's internal pull-up.
 * If GPIO 4 is wired to the player (transistor or level shifter), the pin
 * reads low here, and those tests would send commands to the player, so
 * only the logic tests run. */
static bool gpio4_is_free(void)
{
    gpio_reset_pin(GPIO_NUM_4);
    gpio_set_direction(GPIO_NUM_4, GPIO_MODE_INPUT);
    gpio_set_pull_mode(GPIO_NUM_4, GPIO_PULLUP_ONLY);
    vTaskDelay(pdMS_TO_TICKS(5));
    bool free_pin = gpio_get_level(GPIO_NUM_4) == 1;
    gpio_reset_pin(GPIO_NUM_4);
    return free_pin;
}

void app_main(void)
{
    bool hw = gpio4_is_free();
    if (!hw) {
        printf("\nGPIO 4 is wired to the player: skipping [hw] tests (they would send to it).\n"
               "Disconnect GPIO 4 to run them too.\n");
    }
    UNITY_BEGIN();
    if (hw) unity_run_all_tests();
    else unity_run_tests_by_tag("[hw]", true); /* everything except [hw] */
    UNITY_END();
    printf(hw ? "HW_TESTS_RAN\nTESTS_DONE\n" : "HW_TESTS_SKIPPED\nTESTS_DONE\n");
}
