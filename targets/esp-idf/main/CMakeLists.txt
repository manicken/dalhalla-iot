idf_component_register(
    SRCS "app_main.cpp" # the firmware is src/App (in the dalhal component)
    INCLUDE_DIRS "."
    REQUIRES dalhal esp_http_server
)
