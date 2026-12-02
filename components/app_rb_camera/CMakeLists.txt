idf_component_register(SRCS "rb_camera.cpp"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES mosaico_module_camera mosaico_module_mgr esp_driver_ppa esp_driver_gpio esp_mm freertos log)
