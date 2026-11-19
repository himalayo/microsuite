// Outgoing packets. Each one is a Composer subclass that writes its fields in body().
#pragma once

#include <cstdint>

#include "hotel/codec.hpp"
#include "hotel/packets.hpp"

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

class SecureLoginOKComposer : public Composer {
public:
    SecureLoginOKComposer() : Composer(packets::out::SECURE_LOGIN_OK) {}
};

}  // namespace hotel
