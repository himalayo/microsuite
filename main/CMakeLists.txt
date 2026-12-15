idf_component_register(SRC_DIRS "." "esp"
                       INCLUDE_DIRS "."
                       REQUIRES hotel_core hotel_commands hotel_staff esp_driver_gpio esp_driver_uart esp_event esp_http_server esp_netif esp_timer esp_wifi json mbedtls nvs_flash)
target_compile_options(${COMPONENT_LIB} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-std=gnu++20>)
