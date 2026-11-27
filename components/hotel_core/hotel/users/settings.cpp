#include "hotel/users/settings.hpp"

#include <algorithm>
#include <cstdint>

#include "hotel/hotel.hpp"
#include "hotel/protocol/codec.hpp"
#include "hotel/protocol/packets.hpp"
#include "hotel/users/composers.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

namespace {

constexpr int32_t STAFF_BUBBLES[] = {23, 33, 34};  // Arcturus's commands.cmd_chatcolor.banned_numbers
constexpr int32_t LAST_BUBBLE = 45;               // RoomChatMessageBubbles: past it, the normal one (0)

int32_t volume(int32_t v) { return std::clamp<int32_t>(v, 0, 100); }

}  // namespace

bool on_get_settings(Hotel&, Connection& c, Reader&) {
    return send(c, MeMenuSettingsComposer{*c.user});
}

bool on_save_volumes(Hotel&, Connection& c, Reader& r) {
    const int32_t system = r.i32(), furni = r.i32(), trax = r.i32();
    if (!r.ok()) return false;
    User::ClientSettings& s = c.user->settings;
    s.volume_system = volume(system), s.volume_furni = volume(furni), s.volume_trax = volume(trax);
    c.user->mark_saved();
    return true;
}

bool on_save_setting(Connection& c, uint16_t header, Reader& r) {
    const bool on = r.boolean();
    if (!r.ok()) return false;
    User::ClientSettings& s = c.user->settings;
    switch (header) {
        case packets::in::SAVE_OLD_CHAT: s.old_chat = on; break;
        case packets::in::SAVE_BLOCK_ROOM_INVITES: s.block_room_invites = on; break;
        case packets::in::SAVE_BLOCK_CAMERA_FOLLOW: s.block_camera_follow = on; break;
        default: return true;
    }
    c.user->mark_saved();
    return true;
}

bool on_save_ui_flags(Hotel&, Connection& c, Reader& r) {
    const int32_t flags = r.i32();
    if (!r.ok()) return false;
    c.user->settings.ui_flags = flags;
    c.user->mark_saved();
    return true;
}

bool on_save_chat_bubble(Hotel&, Connection& c, Reader& r) {
    int32_t bubble = r.i32();
    if (!r.ok()) return false;
    User& u = *c.user;
    if (u.rank().any_chat_color != Access::Yes && std::ranges::find(STAFF_BUBBLES, bubble) != std::end(STAFF_BUBBLES)) return true;
    if (bubble < 0 || bubble > LAST_BUBBLE) bubble = 0;
    u.settings.chat_color = bubble;
    u.mark_saved();
    return true;
}

bool on_set_home_room(Hotel&, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    if (!r.ok()) return false;
    User& u = *c.user;
    if (id == u.home_room()) return true;
    u.set_home_room(id);
    return send(c, UserHomeRoomComposer{id, 0}), true;
}

}  // namespace hotel
