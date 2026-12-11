idf_component_register(
        SRCS "mdns_manager.cpp"
        INCLUDE_DIRS "include"
        REQUIRES mdns esp_netif common)
