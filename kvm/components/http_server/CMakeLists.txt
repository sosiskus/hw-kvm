idf_component_register(
        SRCS "httpServer.cpp"
        INCLUDE_DIRS "include"
        REQUIRES esp_http_server esp_http_client common)
