// Which handler each incoming packet goes to. Each module adds its own packets (its route_* function), from the Hotel constructor
// (hotel/hotel.cpp), so no one place has to know them all.
//
// Every handler is called the same way, and one that needs a login (most) is only called for a connection that has one: c.user is
// set. A packet before login that needs one, and a packet nobody handles, are ignored.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "hotel/protocol/codec.hpp"
#include "hotel/protocol/connection.hpp"

namespace hotel {

struct Hotel;

// r is positioned at the packet body. Returns false to close the connection (a malformed packet).
using Handler = bool (*)(Hotel& h, Connection& c, Reader& r);

class Router {
public:
    enum class Needs { login, nothing };

    // header goes to handler from now on. False, adding nothing, when header has a handler already (logged): two modules claiming
    // one packet is a mistake.
    bool add(uint16_t header, Handler handler, Needs needs = Needs::login);
    // Arcturus's getRatelimit: from now on header from one connection is dropped, unanswered, when it comes less than ms after the last
    // one let through. Each module limits its packets as Arcturus does, in its route_* function, after adding them. Every packet
    // runs on the one game thread: without this, one client sending a costly one as fast as it can slows the hotel for all.
    void limit(uint16_t header, int32_t ms);

    // Hands the packet to its handler. True for one nobody handles, or that needs a login the connection does not have.
    bool dispatch(Hotel& h, Connection& c, uint16_t header, Reader& r) const;

    bool handles(uint16_t header) const { return find(header) != nullptr; }
    size_t size() const { return routes_.size(); }
    size_t refused() const { return refused_; }  // adds refused for a header that had a handler

private:
    struct Route {
        uint16_t header;
        Needs needs;
        Handler handler;
        int64_t limit_us = 0;  // limit()'s
    };
    const Route* find(uint16_t header) const;

    std::vector<Route> routes_;  // by header
    size_t refused_ = 0;
};

}  // namespace hotel
