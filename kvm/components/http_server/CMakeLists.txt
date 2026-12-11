idf_component_register(
        SRCS "httpServer.cpp" "main_page.cpp" "admin_main_page.cpp" "login_page.cpp" "first_config_page.cpp" "connect_page.cpp"
        INCLUDE_DIRS "include"
        EMBED_TXTFILES "certs/servercert.pem" "certs/prvtkey.pem"
        REQUIRES esp_https_server esp_http_server esp_http_client common view_controller sessions cookie_manager validation mdns_manager)
