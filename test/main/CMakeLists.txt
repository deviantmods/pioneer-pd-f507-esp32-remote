idf_component_register(SRCS "test_main.c" "test_nec.c"
                       INCLUDE_DIRS "."
                       REQUIRES unity changer
                       WHOLE_ARCHIVE)
