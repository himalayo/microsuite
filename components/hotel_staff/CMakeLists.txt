# hotel_staff: the staff's chat commands, Arcturus-Community's, as a client of the hotel's API of its own, with what staff commands
# may do (staff_grants). Built on hotel_commands' table and client. Built as an ESP-IDF component by the firmware, and as an ordinary
# CMake library anywhere else.
set(HOTEL_STAFF_SOURCES staff.cpp)
if(ESP_PLATFORM)
    idf_component_register(SRCS ${HOTEL_STAFF_SOURCES} INCLUDE_DIRS "." REQUIRES hotel_core hotel_commands)
    target_compile_options(${COMPONENT_LIB} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-std=gnu++20>)
else()
    add_library(hotel_staff STATIC ${HOTEL_STAFF_SOURCES})
    target_include_directories(hotel_staff PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_features(hotel_staff PUBLIC cxx_std_20)
    target_compile_options(hotel_staff PRIVATE -Wall -Wextra)
    target_link_libraries(hotel_staff PUBLIC hotel_commands hotel_core)
endif()
