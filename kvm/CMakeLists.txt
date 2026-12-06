cmake_minimum_required(VERSION 3.22)

configure_file(
        "${CMAKE_CURRENT_SOURCE_DIR}/../web/out/first_config_page.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/components/http_server"
        COPYONLY
)

configure_file(
        "${CMAKE_CURRENT_SOURCE_DIR}/../web/out/login_page.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/components/http_server"
        COPYONLY
)

configure_file(
        "${CMAKE_CURRENT_SOURCE_DIR}/../web/out/main_page.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/components/http_server"
        COPYONLY
)

configure_file(
        "${CMAKE_CURRENT_SOURCE_DIR}/../web/out/connect_page.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/components/http_server"
        COPYONLY
)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
idf_build_set_property(COMPILE_OPTIONS "-Wno-missing-field-initializers" APPEND)
project(kvm)
