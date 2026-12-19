# The hotel as an ordinary Linux server: hotel_core on uWebSockets.  scripts/linux.sh builds and runs it.
#   cmake -S linux -B build-linux -G Ninja && cmake --build build-linux
cmake_minimum_required(VERSION 3.24)
project(hotel_linux C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)  # for scripts/lsp_setup.sh
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()
# -DHOTEL_SANITIZE=thread (or address, undefined...) builds everything below with that sanitizer, uSockets included, so a race
# between the network threads and the game thread is seen wherever it is (scripts/ci_steps.sh tsan).
set(HOTEL_SANITIZE "" CACHE STRING "a -fsanitize= value for the whole build, or empty")
if(HOTEL_SANITIZE)
    add_compile_options(-fsanitize=${HOTEL_SANITIZE} -fno-omit-frame-pointer)
    add_link_options(-fsanitize=${HOTEL_SANITIZE})
endif()

find_package(OpenSSL REQUIRED)  # SHA-256, random bytes, and TLS when HOTEL_TLS_CERT and HOTEL_TLS_KEY are set
find_package(Threads REQUIRED)

include(FetchContent)
# SOURCE_SUBDIR points at a folder that does not exist, so only the sources are fetched; the targets are defined below.
FetchContent_Declare(uwebsockets
    GIT_REPOSITORY https://github.com/uNetworking/uWebSockets.git
    GIT_TAG v20.81.0
    GIT_SHALLOW TRUE
    GIT_SUBMODULES uSockets
    SOURCE_SUBDIR no-cmake)
FetchContent_Declare(cjson
    GIT_REPOSITORY https://github.com/DaveGamble/cJSON.git
    GIT_TAG v1.7.19
    GIT_SHALLOW TRUE
    SOURCE_SUBDIR no-cmake)
FetchContent_MakeAvailable(uwebsockets cjson)

file(GLOB USOCKETS_SOURCES ${uwebsockets_SOURCE_DIR}/uSockets/src/*.c ${uwebsockets_SOURCE_DIR}/uSockets/src/eventing/*.c
                           ${uwebsockets_SOURCE_DIR}/uSockets/src/crypto/*.c ${uwebsockets_SOURCE_DIR}/uSockets/src/crypto/*.cpp)
add_library(usockets STATIC ${USOCKETS_SOURCES})
target_include_directories(usockets PUBLIC ${uwebsockets_SOURCE_DIR}/uSockets/src)
target_compile_definitions(usockets PUBLIC LIBUS_USE_OPENSSL)
target_link_libraries(usockets PUBLIC OpenSSL::SSL OpenSSL::Crypto)
target_compile_options(usockets PRIVATE -Wno-deprecated-declarations)  # its optional DH parameters use OpenSSL 1.1 calls

add_library(uwebsockets INTERFACE)
target_include_directories(uwebsockets SYSTEM INTERFACE ${uwebsockets_SOURCE_DIR}/src)
target_compile_definitions(uwebsockets INTERFACE UWS_NO_ZLIB)
target_link_libraries(uwebsockets INTERFACE usockets)

add_library(cjson STATIC ${cjson_SOURCE_DIR}/cJSON.c)
target_include_directories(cjson PUBLIC ${cjson_SOURCE_DIR})

# Bigger tables than the board's. Every file of hotel_core must see the same values, so they are set before it is added.
add_compile_definitions(HOTEL_MAX_SESSIONS=4096 HOTEL_MAX_SOCKETS=4096 HOTEL_MAX_ROOMS=4096 HOTEL_MAX_PENDING_HASHES=256 HOTEL_MAX_LOCKOUTS=65536
                        HOTEL_MAX_ACCOUNTS=1000000  # saved, so they add up; about 100 bytes each, allocated as they come
                        HOTEL_REDIS_MAX_QUEUED=4096 HOTEL_MAX_OUTBOX=1024 HOTEL_MAX_INVENTORY_ITEMS=10000 HOTEL_MAX_ROOM_ITEMS=2500 HOTEL_WIRED_MAX_QUEUED=1024 HOTEL_WIRED_MAX_DELAYED=5000 HOTEL_ACHIEVEMENTS_BATCH=1024 HOTEL_MAX_OUT_PACKET=1048576
                        HOTEL_PACKET_CHUNK=65536 HOTEL_PACKET_CHUNKS_KEPT=64 HOTEL_CHATLOG_LINES=150 HOTEL_MAX_TICKETS=10000
                        HOTEL_MAX_FORUM_THREADS=100000 HOTEL_MAX_FORUM_POSTS=1000000 HOTEL_MAX_FORUM_TEXT=1073741824 HOTEL_MAX_PETS=1000000
                        # The saved hotel, read whole at start. A bulk is one record: a user with a full inventory, every item with
                        # the most extradata, escaped, is about 10000 * 6 KiB; a record past it is not saved (hotel/persist).
                        HOTEL_RESP_MAX_BULK=67108864 HOTEL_RESP_MAX_ITEMS=4194304)
add_subdirectory(../components/nanopb nanopb)
add_subdirectory(../components/hotel_core hotel_core)
add_subdirectory(../components/hotel_commands hotel_commands)
add_subdirectory(../components/hotel_staff hotel_staff)

add_executable(hotel_server main.cpp platform_linux.cpp rcon.cpp tls.cpp)
target_compile_options(hotel_server PRIVATE -Wall -Wextra)
target_link_libraries(hotel_server PRIVATE hotel_core hotel_commands hotel_staff uwebsockets OpenSSL::Crypto Threads::Threads)
