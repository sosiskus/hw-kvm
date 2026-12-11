idf_component_register(
    SRCS "common.cpp"
    EMBED_FILES "edid.bin"
    INCLUDE_DIRS "include"
    REQUIRES esp_driver_gpio esp_netif lwip
)