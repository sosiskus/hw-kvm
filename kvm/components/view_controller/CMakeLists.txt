idf_component_register(
        SRCS "view_controller.cpp"
        INCLUDE_DIRS "include"
        REQUIRES esp_timer key_value common sessions data_model
        PRIV_REQUIRES mbedtls esp_hw_support)
