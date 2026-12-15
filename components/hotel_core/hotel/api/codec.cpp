#include "hotel/api/codec.hpp"

#include "pb_decode.h"
#include "pb_encode.h"

namespace hotel::api {

bool encode(const pb_msgdesc_t* fields, const void* message, Bytes& out) {
    size_t size = 0;
    if (!pb_get_encoded_size(&size, fields, message)) return false;
    out.resize(size);
    pb_ostream_t stream = pb_ostream_from_buffer(out.data(), out.size());
    return pb_encode(&stream, fields, message) && stream.bytes_written == size;
}

bool decode(const pb_msgdesc_t* fields, const Bytes& bytes, void* message) {
    pb_istream_t stream = pb_istream_from_buffer(bytes.data(), bytes.size());
    return pb_decode(&stream, fields, message);  // on failure it frees what it allocated
}

void release(const pb_msgdesc_t* fields, void* message) { pb_release(fields, message); }

}  // namespace hotel::api
