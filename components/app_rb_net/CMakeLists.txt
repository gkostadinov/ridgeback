idf_component_register(SRCS "rb_net.c"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES app_config esp_wifi esp_netif esp_event esp_timer mbedtls log)
