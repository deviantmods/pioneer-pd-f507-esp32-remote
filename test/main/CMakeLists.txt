idf_component_register(SRCS "test_main.c" "test_nec.c" "test_keys.c" "test_settings.c"
                       INCLUDE_DIRS "."
                       REQUIRES unity changer nvs_flash
                       WHOLE_ARCHIVE)
