idf_component_register(
        SRCS "supervisor.cpp"
        INCLUDE_DIRS "include"
        REQUIRES key_value tiny_fsm common esp_event esp_netif esp_wifi ddc_edid wifi
                 http_server hdmi_capture jpeg_encoder esp_timer esp_driver_gpio data_model mdns_manager)
