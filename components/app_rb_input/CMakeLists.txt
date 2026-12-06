idf_component_register(SRCS "rb_input.cpp"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES esp-mosaico-bsp mosaico_module_interact mosaico_module_joystick mosaico_module_mgr esp_lcd esp_timer esp_iris freertos nvs_flash log espressif__touch_sensor_lowlevel)
