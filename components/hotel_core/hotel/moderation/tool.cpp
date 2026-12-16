// The mod tool's lookups and actions, as Arcturus's modtool events: only for staff who may moderate (moderation.hpp).
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "core/clock.hpp"
#include "core/config.hpp"
#include "hotel/hotel.hpp"
#include "hotel/moderation/handlers.hpp"
#include "hotel/moderation/moderation.hpp"
#include "hotel/moderation/support.hpp"
#include "hotel/moderation/user.hpp"
#include "hotel/rooms/entry.hpp"
#include "hotel/rooms/rights.hpp"
#include "hotel/rooms/rooms.hpp"
#include "hotel/users/composers.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

using namespace moderation;

namespace {

int64_t now_s() { return core::now_us() / core::US_PER_S; }

// The moderator sending this, or nullptr for anyone else.
User* moderator(Connection& c) { return may_moderate(*c.user) ? c.user : nullptr; }

// The lines as shown, oldest gone users left out (as Arcturus's join on users).
std::vector<ShownLine> shown(Hotel& h, const std::vector<const ChatLine*>& lines) {
    std::vector<ShownLine> out;
    out.reserve(lines.size());
    for (const ChatLine* l : lines)
        if (const User* u = h.users.find_by_id(l->user_id)) out.push_back({l->at_s, u->id, u->username(), l->message, false});
    return out;
}

}  // namespace

bool on_mod_user_info(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    if (!r.ok()) return false;
    if (!moderator(c) || id <= 0) return true;
    const User* u = h.users.find_by_id(id);
    if (!u) return true;
    const int64_t now = now_s();
    ModeratedUser m;
    m.id = u->id;
    m.username = u->username();
    m.look = u->look();
    m.minutes_registered = int32_t((now - u->created_s) / 60);
    m.minutes_since_login = u->online() ? 0 : int32_t((now - u->last_online_s) / 60);
    m.online = u->online();
    const UserModeration& um = moderation_of(*u);
    m.calls_for_help = um.calls_for_help;
    m.bans = um.bans;
    m.rank = "Rank (" + std::to_string(u->rank().id) + "): " + std::string(u->rank().name);
    if (const Sanction* s = um.last()) m.last_sanction = sanction_name(find_sanction_level(std::min(s->level, TOP_SANCTION_LEVEL))->type);
    send(c, ModeratorUserInfoComposer{std::move(m)});
    return true;
}

bool on_mod_room_info(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    if (!r.ok()) return false;
    const Room* room = moderator(c) ? h.rooms.find_active(id) : nullptr;
    if (!room) return true;
    bool owner_in = false;
    for (const RoomUnit& unit : room->users()) owner_in = owner_in || unit.user->id == room->owner_id;
    send(c, ModeratorRoomInfoComposer{{room->id, room->user_count(), owner_in, room->owner_id, room->owner_name, room->name,
                                       room->description, room->tags}});
    return true;
}

bool on_mod_room_chatlog(Hotel& h, Connection& c, Reader& r) {
    r.i32();
    const int32_t id = r.i32();
    if (!r.ok()) return false;
    const Room* room = moderator(c) ? h.rooms.find_active(id) : nullptr;
    if (!room) return true;
    send(c, RoomChatlogComposer{{room->id, room->name, shown(h, h.moderation.chat.of_room(room->id))}});
    return true;
}

bool on_mod_user_chatlog(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    if (!r.ok()) return false;
    const User* u = moderator(c) ? h.users.find_by_id(id) : nullptr;
    if (!u) return true;
    // Room by room, newest first: each run of lines in one room is a visit (Arcturus's are its room_enter_log rows).
    std::vector<ShownRoomChat> visits;
    for (const ChatLine* l : h.moderation.chat.of_user(u->id)) {
        const Room* room = h.rooms.find(l->room_id);
        if (!room) continue;
        if (visits.empty() || visits.back().room_id != room->id) visits.push_back({room->id, room->name, {}});
        visits.back().lines.push_back({l->at_s, u->id, u->username(), l->message, false});
    }
    send(c, UserChatlogComposer{u->id, u->username(), std::move(visits)});
    return true;
}

bool on_mod_room_visits(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    if (!r.ok()) return false;
    const User* u = moderator(c) ? h.users.find_by_id(id) : nullptr;
    if (!u) return true;
    // Newest first. The hotel keeps each room once, at its latest visit (User::room_visits); Arcturus lists its last 50 entries.
    std::vector<ShownVisit> visits;
    for (auto v = u->room_visits.rbegin(); v != u->room_visits.rend(); ++v) {
        const Room* room = h.rooms.find(v->room_id);
        if (!room) continue;
        const std::tm tm = dates::utc(v->at_s);
        visits.push_back({room->id, room->name, tm.tm_hour % 12, tm.tm_min});  // Calendar.HOUR: 0 to 11
    }
    send(c, RoomVisitsComposer{u->id, u->username(), std::move(visits)});
    return true;
}

bool on_mod_message(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    const std::string_view message = r.str();
    if (!r.ok()) return false;
    User* target = moderator(c) ? h.users.find_by_id(id) : nullptr;
    if (target && target->online())
        send_to(*target, CodeMessageComposer{packets::out::ISSUE_CLOSE_NOTIFICATION, CodeMessageComposer::HANDLED, std::string(message)});
    return true;
}

bool on_mod_kick(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    const std::string_view message = r.str();
    if (!r.ok()) return false;
    User* target = moderator(c) ? h.users.find_by_id(id) : nullptr;
    if (!target || !target->online() || target->rank().unkickable == Access::Yes) return true;
    if (target->room) leave_room(h, *target, true);
    send_to(*target, CodeMessageComposer{packets::out::ISSUE_CLOSE_NOTIFICATION, CodeMessageComposer::HANDLED, std::string(message)});
    return true;
}

bool on_mod_room_alert(Hotel&, Connection& c, Reader& r) {
    r.i32();  // its type: Arcturus alerts the same way for each
    const std::string_view message = r.str();
    if (!r.ok()) return false;
    User* mod = moderator(c);
    if (mod && mod->room) send_room(*mod->room, GenericAlertComposer{std::string(message)});
    return true;
}

bool on_mod_moderate_room(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    const bool lock = r.i32() == 1, rename = r.i32() == 1, kick = r.i32() == 1;
    if (!r.ok()) return false;
    Room* room = moderator(c) ? h.rooms.find_active(id) : nullptr;
    if (!room) return true;
    if (rename) room->name = std::string(INAPPROPRIATE_ROOM_NAME);
    if (lock) room->state = RoomState::Locked;
    if (rename || lock) h.rooms.changed(*room);
    if (kick) {
        std::vector<User*> out;
        for (RoomUnit& unit : room->users()) {
            User& u = *unit.user;
            if (u.rank().unkickable != Access::Yes && !may_moderate(u) && u.id != room->owner_id) out.push_back(&u);
        }
        for (User* u : out)
            if (u->room == room) kick_from_room(h, *room, *u, false);
    }
    return true;
}

namespace {

// The target of a sanction that needs them online, or nullptr after telling the moderator there is none (Arcturus's
// generic.user.not_found).
User* online_target(Hotel& h, Connection& c, int32_t id) {
    User* target = h.users.find_by_id(id);
    if (target && target->online()) return target;
    send(c, CodeMessageComposer{packets::out::ISSUE_CLOSE_NOTIFICATION, CodeMessageComposer::HANDLED, std::string(USER_NOT_FOUND)});
    return nullptr;
}

}  // namespace

// Alert, mute and trade lock: [int32 user][str message][int32 topic], the trade lock with [int32 hours] before the topic. Each is the
// next sanction of the ladder, of someone online.
bool on_mod_sanction_alert(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    const std::string_view message = r.str();
    r.i32();
    if (!r.ok()) return false;
    User* mod = moderator(c);
    if (!mod) return true;
    if (User* target = online_target(h, c, id)) sanction(h, *target, *mod, message, 0, now_s());
    return true;
}

bool on_mod_sanction_mute(Hotel& h, Connection& c, Reader& r) { return on_mod_sanction_alert(h, c, r); }

bool on_mod_sanction_trade_lock(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    const std::string_view message = r.str();
    const int32_t hours = r.i32();
    r.i32();
    if (!r.ok()) return false;
    User* mod = moderator(c);
    if (!mod) return true;
    // Arcturus keeps the length itself as the lock's end, a time long past.
    const int64_t now = now_s();
    if (User* target = online_target(h, c, id)) sanction(h, *target, *mod, message, now + int64_t(std::max<int32_t>(hours, 0)) * 3600, now);
    return true;
}

// [int32 user][str message][int32 topic][int32 ban type][bool]: the next sanction of the ladder, of anyone, online or not.
bool on_mod_sanction_ban(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    const std::string_view message = r.str();
    r.i32(), r.i32(), r.boolean();
    if (!r.ok()) return false;
    User* mod = moderator(c);
    User* target = mod ? h.users.find_by_id(id) : nullptr;
    if (target) sanction(h, *target, *mod, message, 0, now_s());
    return true;
}

}  // namespace hotel
