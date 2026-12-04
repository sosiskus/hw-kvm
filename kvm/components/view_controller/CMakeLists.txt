idf_component_register(
        SRCS "view_controller.cpp"
        INCLUDE_DIRS "include"
        REQUIRES esp_timer 
        PRIV_REQUIRES supervisor mbedtls esp_hw_support)
