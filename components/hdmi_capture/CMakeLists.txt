idf_component_register(
    SRCS "hdmi_capture.cpp"
    INCLUDE_DIRS "include"
    REQUIRES esp_driver_gpio esp_driver_cam
    PRIV_REQUIRES esp_hal_cam
)