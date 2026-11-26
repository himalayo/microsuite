// Session tokens, shared by every protocol: the REST API creates them, and each WebSocket protocol accepts them.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <string_view>

#include "core/config.hpp"
#include "core/crypto.hpp"

namespace core {

struct Session {
    bool used = false;
    uint32_t id = 0;
    Digest token_hash{};  // only the hash is kept: a memory dump does not reveal usable tokens
    int64_t expires_us = 0;
    char user[32] = "";

    int expires_in_s(int64_t now) const { return static_cast<int>((expires_us - now + US_PER_S - 1) / US_PER_S); }
};

// Called just before a session is removed, so each protocol can disconnect the clients that were using it.
using SessionEndListener = std::function<void(uint32_t id, const char* reason)>;

class SessionStore {
public:
    // Writes a new 256-bit token as 64 hex characters + NUL. Returns nullptr when every slot holds a live session.
    Session* create(const char* user, int ttl_s, char token[65]);

    // A live session, or nullptr. Checks every slot, without stopping at the first match.
    Session* find_by_token(std::string_view token);
    Session* find_by_id(uint32_t id);

    // Every live session of the user called from is now the user called to, so their tokens keep logging in as that user.
    void rename_user(std::string_view from, std::string_view to);

    // Tells every listener, then removes the session. reason is "logout" or "expired".
    void end(uint32_t id, const char* reason);
    void end_expired();

    bool add_end_listener(SessionEndListener listener);

private:
    std::array<Session, MAX_SESSIONS> slots_{};
    std::array<SessionEndListener, 4> listeners_{};
    uint32_t next_id_ = 1;
};

extern SessionStore g_sessions;

}  // namespace core
