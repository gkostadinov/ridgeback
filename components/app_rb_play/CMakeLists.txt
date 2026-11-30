idf_component_register(SRCS "rb_play.cpp"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES app_rb_engine app_rb_display app_rb_hud app_rb_input app_rb_audio esp_timer log)
