idf_component_register(SRCS "test_main.c" "test_nec.c" "test_keys.c" "test_settings.c" "test_util.c" "test_sr_line.c" "test_control.c" "test_logbuf.c" "test_albums.c" "test_plan.c"
                       INCLUDE_DIRS "."
                       REQUIRES unity changer nvs_flash esp_driver_gpio esp_driver_rmt esp_timer
                       WHOLE_ARCHIVE)
