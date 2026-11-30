idf_component_register(SRCS "rb_display.cpp" "rb_overlay.cpp"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES esp-mosaico-bsp esp_lcd esp_driver_gpio esp_timer esp_iris log)
