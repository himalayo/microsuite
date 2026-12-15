# nanopb 0.4.9.1's runtime (https://github.com/nanopb/nanopb, zlib licence, LICENSE.txt), as it is: the protobuf encoder and decoder
# the hotel's module APIs are read and written with (hotel/api). scripts/gen_protos.sh writes the code for the .proto files with
# the same version's generator. For every file that includes pb.h: PB_FIELD_32BIT, fields and messages past 64 KB (a big inventory);
# PB_ENABLE_MALLOC, as strings and lists are pointers (scripts/gen_protos.sh), allocated when decoded.
set(NANOPB_SOURCES pb_common.c pb_encode.c pb_decode.c)
if(ESP_PLATFORM)
    idf_component_register(SRCS ${NANOPB_SOURCES} INCLUDE_DIRS ".")
    target_compile_definitions(${COMPONENT_LIB} PUBLIC PB_FIELD_32BIT PB_ENABLE_MALLOC)
else()
    add_library(nanopb STATIC ${NANOPB_SOURCES})
    target_include_directories(nanopb PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(nanopb PUBLIC PB_FIELD_32BIT PB_ENABLE_MALLOC)
endif()
