idf_component_register(
    SRCS "edid.cpp"
    EMBED_FILES "edid.bin"
    INCLUDE_DIRS "include"
    REQUIRES esp_driver_gpio pthread ulp esp_timer
)

ulp_embed_binary(ulp_main "ulp/edid_lp.cpp" "edid.cpp")