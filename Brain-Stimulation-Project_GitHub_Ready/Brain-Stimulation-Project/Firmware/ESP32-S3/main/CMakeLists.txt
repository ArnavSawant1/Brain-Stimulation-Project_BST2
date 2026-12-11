idf_component_register(SRCS "main.c" "dds_bus.c"
    INCLUDE_DIRS "."
    REQUIRES bt nvs_flash esp_driver_i2c)
