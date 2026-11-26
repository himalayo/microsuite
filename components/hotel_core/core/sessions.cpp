#include "core/sessions.hpp"

#include <cstdio>
#include <cstring>

#include "core/clock.hpp"
#include "platform/platform.hpp"

namespace core {

namespace {
const char* TAG = "sessions";
}

SessionStore g_sessions;

Session* SessionStore::create(const char* user, int ttl_s, char token[65]) {
    const int64_t now = now_us();
    for (Session& s : slots_) {
        if (s.used && now < s.expires_us) continue;
        uint8_t raw[32];
        platform::random_bytes(raw);  // on the ESP32, the hardware RNG: true random once the Wi-Fi radio is on
        for (size_t i = 0; i < sizeof raw; i++) snprintf(token + 2 * i, 3, "%02x", raw[i]);
        s.used = true;
        s.id = next_id_++;
        s.token_hash = sha256(token);
        s.expires_us = now + ttl_s * US_PER_S;
        snprintf(s.user, sizeof s.user, "%s", user);
        return &s;
    }
    return nullptr;
}

void SessionStore::rename_user(std::string_view from, std::string_view to) {
    for (Session& s : slots_)
        if (s.used && std::string_view(s.user) == from) snprintf(s.user, sizeof s.user, "%.*s", int(to.size()), to.data());
}

Session* SessionStore::find_by_token(std::string_view token) {
    const Digest h = sha256(token);
    const int64_t now = now_us();
    Session* found = nullptr;
    for (Session& s : slots_)
        if (digest_equal(s.token_hash, h) && s.used && now < s.expires_us) found = &s;
    return found;
}

Session* SessionStore::find_by_id(uint32_t id) {
    const int64_t now = now_us();
    for (Session& s : slots_)
        if (s.used && s.id == id && now < s.expires_us) return &s;
    return nullptr;
}

void SessionStore::end(uint32_t id, const char* reason) {
    for (SessionEndListener listener : listeners_)
        if (listener) listener(id, reason);
    for (Session& s : slots_)
        if (s.used && s.id == id) s = Session{};
    LOGI(TAG, "session %lu ended: %s", static_cast<unsigned long>(id), reason);
}

void SessionStore::end_expired() {
    const int64_t now = now_us();
    for (Session& s : slots_)
        if (s.used && now >= s.expires_us) end(s.id, "expired");
}

bool SessionStore::add_end_listener(SessionEndListener listener) {
    for (SessionEndListener& l : listeners_) {
        if (!l) {
            l = listener;
            return true;
        }
    }
    return false;
}

}  // namespace core
