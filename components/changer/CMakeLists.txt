idf_component_register(SRCS "nec.c" "keys.c" "settings.c" "sr_line.c" "control.c" "logbuf.c" "albums.c"
                       INCLUDE_DIRS "include"
                       REQUIRES nvs_flash freertos espressif__cjson esp_driver_rmt esp_driver_gpio esp_timer)
