idf_component_register(SRCS "rb_play.cpp"
    INCLUDE_DIRS "include"
    LDFRAGMENTS "linker.lf"
    PRIV_REQUIRES game_ridgeback games_engine app_rb_display app_rb_hud app_rb_input app_rb_audio app_rb_pad app_rb_camera esp_driver_tsens esp_driver_i2c esp-mosaico-bsp esp_app_format esp_timer nvs_flash log)
