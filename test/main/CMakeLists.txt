idf_component_register(SRCS "test_main.c" "test_nec.c" "test_keys.c"
                       INCLUDE_DIRS "."
                       REQUIRES unity changer
                       WHOLE_ARCHIVE)
