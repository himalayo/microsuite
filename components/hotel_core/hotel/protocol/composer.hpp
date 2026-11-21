// The base of every outgoing packet: a Composer subclass writes its fields in body(). Each feature keeps its own composers.hpp.
#pragma once

#include <cstdint>

#include "hotel/protocol/codec.hpp"

namespace hotel {

class Composer {
public:
    explicit Composer(uint16_t header) : header_(header) {}
    virtual ~Composer() = default;

    bool compose(Writer& w) const {
        w.begin(header_);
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
