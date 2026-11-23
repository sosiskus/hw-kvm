idf_component_register(
    SRCS "jpeg_encoder.cpp"
    INCLUDE_DIRS "include"
    REQUIRES simple_hash esp_driver_jpeg common
)