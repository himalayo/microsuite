// Big-endian packet reading and writing. A packet is [int32 length of the rest][int16 header][body].
// Both classes keep a sticky error flag instead of throwing: check ok() after reading or writing. Each knows the protocol revision
// of the connection it reads from or writes for (hotel/protocol/revision.hpp), for a packet whose layout differs in one.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <string_view>

#include "hotel/protocol/revision.hpp"

namespace hotel {

class Reader {
public:
    explicit Reader(std::span<const uint8_t> b, Revision revision = Revision::Nitro) : buf_(b), revision_(revision) {}
    bool ok() const { return ok_; }
    Revision revision() const { return revision_; }
    size_t remaining() const { return buf_.size() - pos_; }

    int32_t i32() {
        if (!need(4)) return 0;
        const uint8_t* p = &buf_[pos_];
        pos_ += 4;
        return int32_t(uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]);
    }
    int16_t i16() {
        if (!need(2)) return 0;
        const uint8_t* p = &buf_[pos_];
        pos_ += 2;
        return int16_t(p[0] << 8 | p[1]);
    }
    bool boolean() { return need(1) && buf_[pos_++] != 0; }
    std::string_view str() {  // [int16 length][utf8]; points into the packet, no copy
        const auto n = uint16_t(i16());
        if (!need(n)) return {};
        std::string_view s(reinterpret_cast<const char*>(buf_.data() + pos_), n);  // data(): pos_ may be the end when n is 0
        pos_ += n;
        return s;
    }

private:
    bool need(size_t n) {
        ok_ = ok_ && n <= buf_.size() - pos_;
        return ok_;
    }

    std::span<const uint8_t> buf_;
    size_t pos_ = 0;
    bool ok_ = true;
    Revision revision_;
};

class Writer {
public:
    explicit Writer(std::span<uint8_t> b, Revision revision = Revision::Nitro) : buf_(b), revision_(revision) {}
    // A Writer that only counts: size() is how many bytes the same writes would take, so the buffer can be sized exactly.
    static Writer measuring(Revision revision = Revision::Nitro) {
        Writer w{{}, revision};
        w.measuring_ = true;
        return w;
    }
    bool ok() const { return ok_; }
    // Not ok because a write did not fit the buffer: in a bigger one it would have been.
    bool full() const { return full_; }
    Revision revision() const { return revision_; }

    Writer& begin(uint16_t header) {
        start_ = pos_;
        if (need(4)) pos_ += 4;  // the length goes here in end()
        return i16(int16_t(header));
    }
    Writer& i32(int32_t v) {
        if (need(4)) {
            put32_at(pos_, uint32_t(v));
            pos_ += 4;
        }
        return *this;
    }
    // An IEEE 754 float, big-endian: Java's DataOutputStream.writeFloat, the clients' readFloat.
    Writer& f32(float v) {
        uint32_t bits = 0;
        std::memcpy(&bits, &v, sizeof bits);
        return i32(int32_t(bits));
    }
    // An IEEE 754 double, big-endian: Java's DataOutputStream.writeDouble, Nitro's readDouble.
    Writer& f64(double v) {
        uint64_t bits = 0;
        std::memcpy(&bits, &v, sizeof bits);
        return i32(int32_t(uint32_t(bits >> 32))).i32(int32_t(uint32_t(bits)));
    }
    Writer& i16(int16_t v) {
        if (need(2)) {
            if (!measuring_) {
                buf_[pos_] = uint16_t(v) >> 8;
                buf_[pos_ + 1] = uint8_t(v);
            }
            pos_ += 2;
        }
        return *this;
    }
    Writer& i8(int8_t v) {
        if (need(1)) {
            if (!measuring_) buf_[pos_] = uint8_t(v);
            pos_++;
        }
        return *this;
    }
    Writer& boolean(bool b) {
        if (need(1)) {
            if (!measuring_) buf_[pos_] = b;
            pos_++;
        }
        return *this;
    }
    Writer& str(std::string_view s) {
        if (s.size() > 0xFFFF) {
            ok_ = false;
            return *this;
        }
        i16(int16_t(s.size()));
        if (need(s.size())) {
            if (!measuring_ && !s.empty()) std::memcpy(&buf_[pos_], s.data(), s.size());
            pos_ += s.size();
        }
        return *this;
    }
    // Bytes as they are: part of a body written earlier, by a Writer of the same revision.
    Writer& raw(std::span<const uint8_t> b) {
        if (need(b.size())) {
            if (!measuring_ && !b.empty()) std::memcpy(&buf_[pos_], b.data(), b.size());
            pos_ += b.size();
        }
        return *this;
    }
    Writer& end() {
        if (ok_) put32_at(start_, uint32_t(pos_ - start_ - 4));  // header + body
        return *this;
    }

    size_t size() const { return pos_; }
    std::span<const uint8_t> bytes() const { return buf_.first(pos_); }

private:
    bool need(size_t n) {
        if (ok_ && !measuring_ && n > buf_.size() - pos_) full_ = true;
        ok_ = ok_ && !full_;
        return ok_;
    }
    void put32_at(size_t at, uint32_t v) {
        if (measuring_) return;
        buf_[at] = v >> 24;
        buf_[at + 1] = v >> 16;
        buf_[at + 2] = v >> 8;
        buf_[at + 3] = v;
    }

    std::span<uint8_t> buf_;
    size_t pos_ = 0, start_ = 0;
    bool ok_ = true;
    bool full_ = false;
    bool measuring_ = false;
    Revision revision_;
};

}  // namespace hotel
