// Moderation, as Arcturus's mod tool: staff with acc_supporttool look users and rooms up, read chat logs, send messages, kick and
// sanction (tool.cpp); users call for help (reports.cpp) and moderators pick their tickets up and close them (issues.cpp);
// sanctions climb a ladder of alerts, mutes and bans (sanctions.cpp, hotel/moderation/support.hpp), and a banned user cannot log in.
//
// Other modules are not called for any of it: room chat comes in as UserChatted, logins as LoginChecking and UserLoggedIn, the clock
// as Housekeeping (hotel/events.hpp). What moderation does to rooms and users goes through their own functions (kicking, muting,
// ignoring, leaving a room).
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <utility>

#include "hotel/moderation/chatlog.hpp"
#include "hotel/moderation/composers.hpp"
#include "hotel/moderation/tickets.hpp"

namespace hotel {

struct Hotel;
struct User;
class Router;

// What the Hotel holds of moderation.
struct Moderation {
    explicit Moderation(std::function<void(int32_t)> on_ticket_change) : tickets(std::move(on_ticket_change)) {}
    TicketStore tickets;
    ChatLogs chat;
};

// acc_supporttool: the mod tool, and everything it asks of the hotel. Without it, Arcturus reports a scripter; here the request is
// ignored.
bool may_moderate(const User& u);

// A message box (GenericAlert): Arcturus's habbo.alert.
void alert(User& u, std::string message);

// IssueInfo for the ticket to everyone online who may moderate (Arcturus's updateTicketToMods).
void tell_moderators(Hotel& h, const Ticket& t, int64_t now_s);

// Arcturus's ModToolSanctions.run, with hotel.sanctions.enabled as the data has it: whatever the moderator chose, the target's next
// level of the ladder (the first, or one past their last sanction, at most the top), which is recorded, puts them on probation and
// does what it says: an alert (to someone online), a mute (likewise) or a ban. trade_locked_until_s: 0, or until when a trade lock
// chosen holds (the hotel has no trading to lock yet).
void sanction(Hotel& h, User& target, const User& mod, std::string_view reason, int64_t trade_locked_until_s, int64_t now_s);

// Arcturus's ModToolManager.ban, of the account: not of someone of a higher rank than mod. Their connection is closed, and they
// cannot log in for seconds.
void ban(Hotel& h, User& target, const User& mod, std::string_view reason, int64_t seconds, int64_t now_s);

// Closes the ticket (Arcturus's closeTicketAs...): the reporter, when online, is told how (code: IssueCloseNotification's; < 0 for
// nothing), the moderators see it closed, and it is gone (issues.cpp).
void close_ticket(Hotel& h, Ticket& t, int32_t code, std::string message);

// Reports on topics not for the moderators whose time has come handle themselves (reports.cpp).
void self_handle_tickets(Hotel& h, int64_t now_s);

// The user's sanction status as SanctionStatus shows it (Arcturus's ModToolSanctionInfoComposer).
ShownSanction shown_sanction(const User& u, int64_t now_s);

void listen_moderation(Hotel& h);
void route_moderation(Router& router);

}  // namespace hotel
