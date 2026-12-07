#include <stdio.h>
#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "unity.h"

/* The line tests loop the signal back through GPIO 4's internal pull-up.
 * If GPIO 4 is wired to the player (transistor or level shifter), the pin
 * reads low here, and running the tests would send commands to the player.
 * Refuse instead. */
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
    if (!gpio4_is_free()) {
        printf("\nGPIO 4 is connected to something (reads LOW with pull-up).\n"
               "Disconnect it from the player before running the tests.\n"
               "0 Tests 1 Failures 0 Ignored\nTESTS_DONE\n");
        return;
    }
    UNITY_BEGIN();
    unity_run_all_tests();
    UNITY_END();
    printf("TESTS_DONE\n");
}
