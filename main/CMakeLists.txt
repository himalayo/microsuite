idf_component_register(SRC_DIRS "." "core" "rest" "ws" "hotel" "web"
                       INCLUDE_DIRS "."
                       REQUIRES esp_event esp_http_server esp_netif esp_timer esp_wifi json mbedtls nvs_flash)
target_compile_options(${COMPONENT_LIB} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-std=gnu++20>)
