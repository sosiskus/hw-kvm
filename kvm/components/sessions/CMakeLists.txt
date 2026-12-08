idf_component_register(
        SRCS "sessions.cpp"
        INCLUDE_DIRS "include"
        REQUIRES esp_timer key_value
        PRIV_REQUIRES esp_hw_support)
