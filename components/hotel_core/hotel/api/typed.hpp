// What the hotel's typed API (hotel/api/client.hpp, and each module's hotel/<module>/<module>.api.hpp, written by
// scripts/gen_protos.sh from the .proto files) is made of: a call's Result, the callback it is given to, the Answer a module gives
// it with, and the Arena that holds what a message's nanopb form points at while it is encoded. nanopb stays underneath, as the wire format; nothing above it sees
// a tag, a union, a count or a char*.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "hotel/api/api.pb.h"
#include "hotel/api/local.hpp"

namespace hotel::api {

// api.proto's Status.
enum class Status : int32_t {
    OK = hotel_api_Status_OK,
    NOT_FOUND = hotel_api_Status_NOT_FOUND,      // the user, room, unit or item asked about is not there
    REFUSED = hotel_api_Status_REFUSED,          // not allowed (not granted, too), or not possible now
    BAD_REQUEST = hotel_api_Status_BAD_REQUEST,  // the request was not understood
    UNAVAILABLE = hotel_api_Status_UNAVAILABLE,  // the hotel could not answer (Redis is down, say)
};

// A call's answer: its status, and what it answers when OK. A call whose answer is Done has nothing more than the status.
template <typename T>
struct Result {
    Status status = Status::UNAVAILABLE;
    std::optional<T> value = std::nullopt;  // set when OK, and the hotel answered what the call answers

    bool ok() const { return value.has_value(); }
    explicit operator bool() const { return ok(); }
    const T& operator*() const { return *value; }
    const T* operator->() const { return &*value; }
};

// Where a call's Result goes, on the client's own thread (local.hpp). None: the call is made, and its answer not waited for.
template <typename T>
using Then = std::function<void(const Result<T>&)>;

// What a request's nanopb form points at that is not in the request itself (the arrays of its repeated fields), held until the
// request has been encoded: a call's Arena lasts the call.
class Arena {
public:
    template <typename T>
    T* array(size_t n) {
        if (n == 0) return nullptr;
        auto held = std::make_shared<std::vector<T>>(n);
        T* data = held->data();
        held_.push_back(std::move(held));
        return data;
    }

private:
    std::vector<std::shared_ptr<void>> held_;
};

// Where a call's answer goes, from the module that serves it (hotel/<module>/api.cpp): the answer, which is OK, or a status alone;
// once, now or later (it may be kept, and copied, as Reply). What the answer holds need only last the call: it is encoded then.
template <typename T>
class Answer {
public:
    using Put = void (*)(const T&, hotel_api_Answer&, Arena&);  // the answer into its place in api.proto's Answer; none for Done
    Answer(Reply reply, Put put) : reply_(reply), put_(put) {}

    void operator()(const T& value) const {
        if (!put_) return reply_.status(hotel_api_Status_OK);
        Arena arena;
        hotel_api_Answer a = hotel_api_Answer_init_zero;
        put_(value, a, arena);
        reply_(a);
    }
    void status(Status status) const { reply_.status(hotel_api_Status(status)); }
    // The client that asked (what a module keeps for it is forgotten when it disconnects: Api::on_disconnect).
    ClientId client() const { return reply_.client(); }

private:
    Reply reply_;
    Put put_;
};

namespace pb {
// nanopb's strings are char*, read only while encoding: the request's own std::string is pointed at, never copied.
inline char* str(const std::string& s) { return const_cast<char*>(s.c_str()); }
inline std::string str(const char* s) { return s ? s : ""; }

// The request sent, and its answer read (by read, nullopt when the hotel answered something else) into then's Result.
template <typename T, typename Read>
bool call(Local& local, const hotel_api_Request& request, Then<T> then, Read read) {
    if (!then) return local.call(request);
    return local.call(request, [then = std::move(then), read](const hotel_api_Answer& a) {
        Result<T> r{.status = Status(a.status), .value = std::nullopt};
        if (a.status == hotel_api_Status_OK) r.value = read(a);
        then(r);
    });
}
}  // namespace pb

}  // namespace hotel::api
