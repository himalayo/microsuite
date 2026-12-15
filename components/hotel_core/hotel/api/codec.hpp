// The API's messages as bytes, nanopb's way (what goes on a Link): encoded from a struct whose strings and lists point at the
// sender's data, decoded into one whose strings and lists are allocated, and freed with it.
#pragma once

#include <utility>

#include "hotel/api/link.hpp"
#include "pb.h"

namespace hotel::api {

// False: the message cannot be encoded (a field past nanopb's limits).
bool encode(const pb_msgdesc_t* fields, const void* message, Bytes& out);

// A message decoded from bytes, freed when this goes. ok() false: the bytes were not one (and nothing is kept).
template <typename T>
class Decoded {
public:
    Decoded(const pb_msgdesc_t* fields, const Bytes& bytes);
    ~Decoded();
    Decoded(const Decoded&) = delete;
    Decoded& operator=(const Decoded&) = delete;
    bool ok() const { return ok_; }
    const T& operator*() const { return message_; }
    const T* operator->() const { return &message_; }

private:
    const pb_msgdesc_t* fields_;
    T message_{};
    bool ok_;
};

bool decode(const pb_msgdesc_t* fields, const Bytes& bytes, void* message);
void release(const pb_msgdesc_t* fields, void* message);

template <typename T>
Decoded<T>::Decoded(const pb_msgdesc_t* fields, const Bytes& bytes) : fields_(fields), ok_(decode(fields, bytes, &message_)) {}

template <typename T>
Decoded<T>::~Decoded() {
    if (ok_) release(fields_, &message_);
}

}  // namespace hotel::api
