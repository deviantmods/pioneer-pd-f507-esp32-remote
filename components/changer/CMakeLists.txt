idf_component_register(SRCS "nec.c" "keys.c" "settings.c"
                       INCLUDE_DIRS "include"
                       REQUIRES nvs_flash freertos espressif__cjson)
