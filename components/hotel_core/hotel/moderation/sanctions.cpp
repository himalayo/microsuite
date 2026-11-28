// Sanctions and bans (hotel/moderation/moderation.hpp), and what the user is told of them.
#include <algorithm>
#include <cstdint>
#include <string>

#include "hotel/common/dates.hpp"
#include "hotel/common/permissions.hpp"
#include "hotel/hotel.hpp"
#include "hotel/moderation/moderation.hpp"
#include "hotel/moderation/support.hpp"
#include "hotel/rooms/chat.hpp"
#include "hotel/users/composers.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

using namespace moderation;

namespace {

constexpr int64_t S_PER_HOUR = 3600;
constexpr int64_t S_PER_DAY = 86400;

const SanctionLevel& level_or_top(int32_t level) {
    const SanctionLevel* l = find_sanction_level(std::clamp<int32_t>(level, 1, TOP_SANCTION_LEVEL));
    return *l;
}

}  // namespace

bool may_moderate(const User& u) { return u.rank().support_tool == Access::Yes; }

void alert(User& u, std::string message) { send_to(u, GenericAlertComposer{std::move(message)}); }

void tell_moderators(Hotel& h, const Ticket& t, int64_t now_s) {
    const IssueInfoComposer info{t, now_s};
    for (Connection& c : h.clients)
        if (c.authed && c.user && c.user->connection == &c && may_moderate(*c.user)) send(c, info);
}

void ban(Hotel& h, User& target, const User& mod, std::string_view reason, int64_t seconds, int64_t now_s) {
    if (mod.rank().id < target.rank().id) return;
    UserModeration& m = target.moderation;
    m.banned_until_s = now_s + seconds;
    m.ban_reason = std::string(reason);
    m.bans++;
    target.mark_saved();
    if (Connection* c = connection_of(target)) disconnect(*c);
}

void sanction(Hotel& h, User& target, const User& mod, std::string_view reason, int64_t trade_locked_until_s, int64_t now_s) {
    const Sanction* last = target.moderation.last();
    const SanctionLevel& l = level_or_top(last ? last->level + 1 : 1);
    // Arcturus marks a sanction muted only when it came from a mute with one before it, and passes its mute length in hours where it
    // reads seconds (a ban of 18 seconds for 18 hours): here a mute level is muted for its hours, and a ban lasts its hours.
    Sanction s;
    s.level = l.level;
    s.probation_until_s = now_s + l.probation_days * S_PER_DAY;
    s.reason = std::string(reason);
    s.trade_locked_until_s = trade_locked_until_s;
    s.muted = l.type == SanctionType::Mute;
    s.mute_until_s = s.muted ? now_s + l.hours * S_PER_HOUR : 0;
    target.moderation.sanctions.push_back(s);
    if (trade_locked_until_s > 0) target.can_trade = false;  // ModToolSanctionTradeLockEvent
    target.mark_saved();
    switch (l.type) {
        case SanctionType::Alert:
            if (target.online()) alert(target, std::string(reason));
            break;
        case SanctionType::Mute:
            if (target.online()) mute_user(target, int32_t(l.hours * S_PER_HOUR));
            break;
        case SanctionType::Ban: ban(h, target, mod, reason, l.hours * S_PER_HOUR, now_s); break;
    }
}

ShownSanction shown_sanction(const User& u, int64_t now_s) {
    ShownSanction shown;
    shown.probation_start = dates::java_date(now_s);
    const auto& all = u.moderation.sanctions;
    if (all.empty() || all.back().probation_until_s == 0) return shown;  // none, or its probation over: as if none
    const Sanction& s = all.back();
    const SanctionLevel& l = level_or_top(s.level);
    // Arcturus has no level after the top one, and sends nothing then; the top one is shown as next instead.
    const SanctionLevel& next = level_or_top(s.level + 1);
    shown.had_one_before = all.size() > 1 && all[all.size() - 2].probation_until_s > 0;
    shown.on_probation = s.probation_until_s >= now_s;
    shown.type = sanction_name(l.type);
    shown.hours = l.hours;
    if (!s.reason.empty()) shown.reason = s.reason;
    shown.probation_start = dates::java_date(s.probation_until_s - l.probation_days * S_PER_DAY);
    shown.next_type = sanction_name(next.type);
    shown.next_hours = next.hours;
    shown.muted = s.muted;
    if (s.trade_locked_until_s > 0) shown.trade_locked_until = dates::java_date(s.trade_locked_until_s);
    return shown;
}

}  // namespace hotel
