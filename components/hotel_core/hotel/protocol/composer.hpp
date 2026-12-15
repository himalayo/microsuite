// The base of every outgoing packet: a Composer subclass writes its fields in body(). Each feature keeps its own composers.hpp.
// header is the packet's id (packets.hpp); it goes out as the Writer's revision numbers it, and a packet the revision does not have
// is not composed at all (compose is false). body() asks w.revision() when its layout differs in one.
#pragma once

#include <cstdint>

#include "hotel/protocol/codec.hpp"
#include "hotel/protocol/revision.hpp"

namespace hotel {

class Composer {
public:
    explicit Composer(uint16_t header) : header_(header) {}
    virtual ~Composer() = default;

    bool compose(Writer& w) const {
        const uint16_t wire = wire_header(w.revision(), header_);
        if (!wire) return false;
        w.begin(wire);
        body(w);
        w.end();
        return w.ok();
    }

protected:
    virtual void body(Writer&) const {}

private:
    uint16_t header_;
};

}  // namespace hotel
