// What moderation hears of the rest of the hotel (hotel/events.hpp).
#include <algorithm>
#include <cstdint>
#include <vector>

#include "core/clock.hpp"
#include "hotel/common/permissions.hpp"
#include "hotel/events.hpp"
#include "hotel/hotel.hpp"
#include "hotel/moderation/moderation.hpp"
#include "hotel/moderation/support.hpp"
#include "hotel/moderation/user.hpp"
#include "hotel/rooms/chat.hpp"
#include "hotel/rooms/rooms.hpp"
#include "hotel/users/users.api.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

using namespace moderation;

namespace {

int64_t now_s() { return core::now_us() / core::US_PER_S; }

void log_chat(Hotel& h, const UserChatted& e) { h.moderation.chat.add(now_s(), e.room.id, e.user.id, e.message); }

void forget_removed_room(Hotel& h, const RoomChanged& e) {
    if (!h.rooms.find(e.room_id)) h.moderation.chat.forget_room(e.room_id);
}

void forget_removed_user(Hotel& h, const UserRemoving& e) { h.moderation.chat.forget_user(e.user.id); }

// The staff's description of a user (the users API's Describe): their bans, in Unix seconds.
void describe_bans(Hotel&, const UserDescribing& e) {
    const UserModeration& m = moderation_of(e.user);
    e.details.total_bans = m.bans;
    e.details.banned = m.banned(now_s());
    e.details.ban_reason = m.ban_reason;
    e.details.banned_until_s = m.banned_until_s ? m.banned_until_s + core::unix_offset_s() : 0;
}

// Arcturus's SecureLoginEvent: a banned account is turned away.
void refuse_banned(Hotel&, const LoginChecking& e) {
    if (moderation_of(e.user).banned(now_s())) e.refused = true;
}

// Arcturus's ModToolComposer, sent at login to staff with acc_supporttool: the open tickets (for those who see the queue, at most
// INIT_TICKETS, by id), and what the tool may do.
void send_mod_tool(Hotel& h, User& u) {
    const Rank& rank = u.rank();
    std::vector<const Ticket*> tickets;
    if (rank.modtool_ticket_q == Access::Yes)
        for (const Ticket& t : h.moderation.tickets.all()) {
            if (tickets.size() >= INIT_TICKETS) break;
            if (t.state != TicketState::Closed) tickets.push_back(&t);
        }
    const ModToolPermissions can{rank.modtool_ticket_q == Access::Yes, rank.modtool_user_logs == Access::Yes,
                                 rank.modtool_user_alert == Access::Yes, rank.modtool_user_kick == Access::Yes,
                                 rank.modtool_user_ban == Access::Yes,  rank.modtool_room_info == Access::Yes,
                                 rank.modtool_room_logs == Access::Yes};
    send_to(u, ModeratorInitComposer{std::move(tickets), can, USER_PRESETS, ISSUE_CATEGORIES, ROOM_PRESETS, now_s()});
}

// At login, as Arcturus's SecureLoginEvent with sanctions on: the mod tool for staff; the last sanction's status while on
// probation, or its probation ended once over; a trade lock and a mute ended once over, and a mute still on applied again.
void on_logged_in(Hotel& h, const UserLoggedIn& e) {
    User& u = e.user;
    if (may_moderate(u)) send_mod_tool(h, u);
    auto& sanctions = moderation_of(u).sanctions;
    if (sanctions.empty()) return;
    const int64_t now = now_s();
    Sanction& s = sanctions.back();
    if (s.probation_until_s > now) {
        send_to(u, SanctionStatusComposer{shown_sanction(u, now)});
    } else if (s.probation_until_s != 0) {
        s.probation_until_s = 0;
        u.mark_saved();
    }
    if (s.trade_locked_until_s != 0 && s.trade_locked_until_s <= now) {  // the trade lock is over
        s.trade_locked_until_s = 0;
        u.can_trade = true;
        u.mark_saved();
    } else if (s.trade_locked_until_s != 0) {
        u.can_trade = false;
    }
    if (s.muted && s.mute_until_s != 0) {
        if (s.mute_until_s <= now) {
            s.mute_until_s = 0;
            u.mark_saved();
        } else if (mute_left(u) == 0) {
            // Arcturus passes the milliseconds left as seconds; the seconds left are muted here.
            mute_user(u, int32_t(std::min<int64_t>(s.mute_until_s - now, INT32_MAX)));
        }
    }
}

void on_housekeeping(Hotel& h, const Housekeeping& e) { self_handle_tickets(h, e.now_s); }

}  // namespace

void listen_moderation(Hotel& h) {
    h.rooms.events.listen<UserChatted>(log_chat);
    h.events.listen<RoomChanged>(forget_removed_room);
    h.events.listen<UserRemoving>(forget_removed_user);
    h.events.listen<LoginChecking>(refuse_banned);
    h.events.listen<UserLoggedIn>(on_logged_in);
    h.events.listen<Housekeeping>(on_housekeeping);
    h.events.listen<UserDescribing>(describe_bans);
}

}  // namespace hotel
