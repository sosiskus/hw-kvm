idf_component_register(
        SRCS "cookie_manager.cpp"
        INCLUDE_DIRS "include"
        REQUIRES esp_http_server common sessions)
