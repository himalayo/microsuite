# hotel_commands: the hotel's chat commands, Arcturus-Community's, as a client of the hotel's API (hotel_core's hotel/api). It
# includes nothing of hotel_core but the API (hotel/api/local.hpp and the modules' generated .pb.h): scripts/host_test.sh checks.
# Built as an ESP-IDF component by the firmware, and as an ordinary CMake library anywhere else.
set(HOTEL_COMMANDS_SOURCES client.cpp commands.cpp arcturus.cpp)
if(ESP_PLATFORM)
    idf_component_register(SRCS ${HOTEL_COMMANDS_SOURCES} INCLUDE_DIRS "." REQUIRES hotel_core)
    target_compile_options(${COMPONENT_LIB} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-std=gnu++20>)
else()
    add_library(hotel_commands STATIC ${HOTEL_COMMANDS_SOURCES})
    target_include_directories(hotel_commands PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_features(hotel_commands PUBLIC cxx_std_20)
    target_compile_options(hotel_commands PRIVATE -Wall -Wextra)
    target_link_libraries(hotel_commands PUBLIC hotel_core)
endif()
