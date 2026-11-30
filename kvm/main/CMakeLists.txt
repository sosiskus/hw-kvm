idf_component_register(SRCS "kvm.cpp"
                    INCLUDE_DIRS "."
                    REQUIRES jpeg_encoder wifi hdmi_capture ddc_edid supervisor)
