// Arcturus Morningstar's staff commands (Arcturus-Community's habbohotel/commands), as rows of a command table of their own: what
// each says and does, the texts it says it with (emulator_texts, read when the command runs), and who may use it (the base data's
// permissions table: each cmd_* column is the Administrators'). As the members' (hotel_commands/arcturus.cpp), each asks the hotel
// what it needs through the API, decides whether it takes the line (Arcturus's handle returning true) or has it said, and then does
// what it does, in Arcturus's order.
//
// Not as Arcturus: :userinfo leaves out the email, the addresses, the name changes and the other accounts from the same address,
// which the hotel does not keep; :transform lists no pets and turns nobody into one; :ha reaches users who block staff alerts too,
// which the hotel has no setting for.
#include "staff.hpp"

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace staff {

namespace {

using commands::BUBBLE_ALERT;
using commands::Call;
using commands::Command;
using commands::java_int;
using commands::Keys;
using commands::replace;
using commands::Result;
using commands::Values;
using CallPtr = std::shared_ptr<Call>;
namespace api = hotel::api;
namespace inventory = hotel::api::inventory;
namespace moderation = hotel::api::moderation;
namespace rooms = hotel::api::rooms;
namespace settings = hotel::api::settings;
namespace users = hotel::api::users;
namespace wallet = hotel::api::wallet;

constexpr int32_t EFFECT_MOONWALK = 136;
constexpr int32_t MAX_USERS_MAX = 9998;  // :setmax takes 1 to 9998
constexpr int32_t MUTE_FOR_EVER = INT32_MAX;
constexpr std::string_view STAFF = "0000001";  // every cmd_* column of the staff's: Administrators only

// Java's StringBuilder of params from i, each followed by a space.
std::string join(const Call& c, size_t from) {
    std::string s;
    for (size_t i = from; i < c.size(); i++) s.append(c.word(i)).append(" ");
    return s;
}

// The texts, then f with them.
template <typename F>
void with_texts(const CallPtr& c, std::vector<std::string> keys, F f) {
    c->texts(std::move(keys), [c, f](const Values& t) { f(t); });
}

// Arcturus's habbo.whisper(text, RoomChatMessageBubbles.ALERT) to the caller: the text by key, with what is replaced in it.
void tell(const CallPtr& c, std::string key, std::vector<std::pair<std::string, std::string>> with = {}) {
    with_texts(c, {key}, [c, key, with = std::move(with)](const Values& t) {
        std::string text(t.get(key));
        for (const auto& [what, by] : with) text = replace(std::move(text), what, by);
        c->whisper(text, BUBBLE_ALERT);
    });
}

// The caller, then f with them; nothing when the hotel no longer has them.
template <typename F>
void with_caller(const CallPtr& c, F f) {
    c->hotel.users.get_user({.user_id = c->user_id}, [c, f](const Result<users::User>& me) {
        if (me) f(*me);
    });
}

std::string_view gender_key(const users::User& u) { return u.gender == "M" ? "gender.him" : "gender.her"; }

// ---- to users ----

// :alert user message, as AlertCommand: an alert signed by the caller.
void alert(const CallPtr& c) {
    c->taken();
    if (c->size() < 2) return tell(c, "commands.error.cmd_alert.forgot_username");
    if (c->size() < 3) return tell(c, "commands.error.cmd_alert.forgot_message");
    const std::string name(c->word(1)), message = join(*c, 2);
    with_caller(c, [c, name, message](const users::User& me) {
        c->hotel.users.get_user({.username = name, .online = true}, [c, name, message, me](const Result<users::User>& target) {
            if (!target) return tell(c, "commands.error.cmd_alert.user_offline", {{"%user%", name}});
            c->hotel.users.alert({.user_id = target->id, .text = message + "\r\n    -" + me.username});
            tell(c, "commands.succes.cmd_alert.message_send", {{"%user%", name}});
        });
    });
}

// :ha message, as HotelAlertCommand: a staff alert to everyone online, signed.
void hotel_alert(const CallPtr& c) {
    c->taken();
    if (c->size() <= 1) return tell(c, "commands.error.cmd_ha.forgot_message");
    const std::string message = join(*c, 1);
    with_caller(c, [c, message](const users::User& me) { c->hotel.users.alert_all({.text = message + "\r\n-" + me.username}); });
}

// :staffonline [rank], as StaffOnlineCommand: who is online from the rank up (commands.cmd_staffonline.min_rank), by id, in an alert.
void staff_online(const CallPtr& c) {
    c->taken();
    std::optional<int32_t> asked;
    if (c->size() >= 2) {
        asked = java_int(c->word(1));
        if (!asked) return tell(c, "commands.error.cmd_staffonline.numbers_only");
        if (*asked < 1) return tell(c, "commands.error.cmd_staffonline.positive_only");
    }
    c->settings({"commands.cmd_staffonline.min_rank"}, [c, asked](const Values& s) {
        const int32_t min_rank = asked.value_or(java_int(s.get("commands.cmd_staffonline.min_rank", "0")).value_or(0));
        c->hotel.users.list_online({.min_rank = min_rank}, [c](const Result<users::Users>& online) {
            const std::vector<users::User> staff = online ? online->users : std::vector<users::User>();
            with_texts(c, {"commands.generic.cmd_staffonline.staffs"}, [c, staff](const Values& t) {
                std::string message(t.get("commands.generic.cmd_staffonline.staffs"));
                message += "\r\n";
                for (const users::User& u : staff) message += u.username + ": " + u.rank_name + "\r";
                c->alert(message);
            });
        });
    });
}

// :userinfo user, as UserInfoCommand: what staff are told of them, in an alert.
void user_info(const CallPtr& c) {
    c->taken();
    if (c->size() < 2) return tell(c, "commands.error.cmd_userinfo.forgot_username");
    const std::string name(c->word(1));
    c->hotel.users.describe({.username = name}, [c, name](const Result<users::Details>& d) {
        if (!d) return tell(c, "commands.error.cmd_userinfo.not_found", {{"%user%", name}});
        std::vector<std::string> keys = {"command.cmd_userinfo.userinfo", "command.cmd_userinfo.user_id", "command.cmd_userinfo.user_name",
                                         "command.cmd_userinfo.motto", "command.cmd_userinfo.rank", "command.cmd_userinfo.online",
                                         "command.cmd_userinfo.achievement_score", "command.cmd_userinfo.total_bans",
                                         "command.cmd_userinfo.banned", "command.cmd_userinfo.ban_info", "command.cmd_userinfo.currencies",
                                         "command.cmd_userinfo.credits", "command.cmd_userinfo.current_activity", "command.cmd_userinfo.room",
                                         "command.cmd_userinfo.respect_left", "command.cmd_userinfo.pet_respect_left",
                                         "command.cmd_userinfo.allow_trade", "command.cmd_userinfo.allow_follow",
                                         "command.cmd_userinfo.allow_friend_request", "generic.yes", "generic.no"};
        for (const auto& [type, amount] : d->currencies) keys.push_back("seasonal.name." + std::to_string(type));
        with_texts(c, std::move(keys), [c, d = *d](const Values& t) {
            const auto yes_no = [&](bool b) { return std::string(t.get(b ? "generic.yes" : "generic.no")); };
            const auto line = [&](std::string_view key, const std::string& value) { return std::string(t.get(key)) + ": " + value + "\r"; };
            const users::User& u = d.user;
            const std::string id = std::to_string(u.id);
            std::string m = std::string(t.get("command.cmd_userinfo.userinfo")) + ": " + " <b>" + u.username + "</b> (<b>" + id + "</b>)\r";
            m += line("command.cmd_userinfo.user_id", id);
            m += line("command.cmd_userinfo.user_name", u.username);
            m += line("command.cmd_userinfo.motto", replace(replace(u.motto, "<", "["), ">", "]"));
            m += std::string(t.get("command.cmd_userinfo.rank")) + ": " + u.rank_name + " (" + std::to_string(u.rank) + ") \r";
            m += line("command.cmd_userinfo.online", yes_no(u.online));
            if (u.online) m += line("command.cmd_userinfo.achievement_score", std::to_string(d.achievement_score));
            m += line("command.cmd_userinfo.total_bans", std::to_string(d.total_bans));
            m += std::string(t.get("command.cmd_userinfo.banned")) + ": " + yes_no(d.banned) + "\r\r";
            if (d.banned) m += "<b>" + std::string(t.get("command.cmd_userinfo.ban_info")) + "</b>\r" + d.ban_reason + "\r";
            m += "<b>" + std::string(t.get("command.cmd_userinfo.currencies")) + "</b>\r";
            m += line("command.cmd_userinfo.credits", std::to_string(d.credits));
            for (const auto& [type, amount] : d.currencies)
                if (amount != 0) m += line("seasonal.name." + std::to_string(type), std::to_string(amount));  // those the user has
            m += "\r";
            if (u.online) {
                m += "<b>" + std::string(t.get("command.cmd_userinfo.current_activity")) + "</b>\r";
                m += std::string(t.get("command.cmd_userinfo.room")) + ": " +
                     (u.room_id ? d.room_name + "(" + std::to_string(u.room_id) + ")\r" : std::string("-"));
                m += line("command.cmd_userinfo.respect_left", std::to_string(d.respect_left));
                m += line("command.cmd_userinfo.pet_respect_left", std::to_string(d.pet_respect_left));
                m += line("command.cmd_userinfo.allow_trade", yes_no(u.can_trade));
                m += line("command.cmd_userinfo.allow_follow", yes_no(true));
                m += line("command.cmd_userinfo.allow_friend_request", yes_no(true));
            }
            c->alert(m);
        });
    });
}

// :disconnect user, as DisconnectCommand: their connection closed, unless they are the caller or of a higher rank.
void disconnect(const CallPtr& c) {
    c->taken();
    if (c->size() < 2) return tell(c, "commands.error.cmd_disconnect.forgot_username");
    const std::string name(c->word(1));
    with_caller(c, [c, name](const users::User& me) {
        if (commands::iequals(name, me.username)) return tell(c, "commands.error.cmd_disconnect.disconnect_self");
        c->hotel.users.get_user({.username = name, .online = true}, [c, name, me](const Result<users::User>& target) {
            if (!target) return tell(c, "commands.error.cmd_disconnect.user_offline");
            if (target->rank > me.rank) return tell(c, "commands.error.cmd_disconnect.higher_rank");
            c->hotel.users.disconnect({.user_id = target->id});
            tell(c, "commands.succes.cmd_disconnect.disconnected", {{"%user%", name}});
        });
    });
}

// ---- currencies and badges ----

// A currency given as Arcturus's :credits, :pixels and :points tell it: the receiver whispered in a room or alerted outside one,
// then the caller whispered.
void tell_given(const CallPtr& c, const users::User& target, std::string received_key, std::string send_key,
                std::vector<std::pair<std::string, std::string>> with, std::vector<std::string> more_keys = {}) {
    more_keys.push_back(received_key);
    more_keys.push_back(send_key);
    with_texts(c, std::move(more_keys), [c, target, received_key, send_key, with = std::move(with)](const Values& t) {
        const auto fill = [&](std::string text) {
            for (const auto& [what, by] : with) text = replace(std::move(text), what, by);
            return text;
        };
        const std::string received = fill(std::string(t.get(received_key)));
        if (target.room_id) c->hotel.rooms.whisper({.user_id = target.id, .text = std::string(received), .bubble = BUBBLE_ALERT});
        else c->hotel.users.alert({.user_id = target.id, .text = std::string(received)});
        c->whisper(fill(std::string(t.get(send_key))), BUBBLE_ALERT);
    });
}

// :credits user amount, as CreditsCommand: to anyone with an account, online or not.
void credits(const CallPtr& c) {
    c->taken();
    if (c->size() != 3) return tell(c, "commands.error.cmd_credits.invalid_amount");
    const std::string name(c->word(1));
    const std::optional<int32_t> amount = java_int(c->word(2));
    c->hotel.users.get_user({.username = name}, [c, name, amount](const Result<users::User>& target) {
        if (!target) {
            if (amount)  // Arcturus reads the amount for the text, and throws on one that is not a number
                tell(c, "commands.error.cmd_credits.user_not_found", {{"%amount%", std::to_string(*amount)}, {"%user%", name}});
            return;
        }
        if (!amount) return tell(c, "commands.error.cmd_credits.invalid_amount");
        const std::string n = std::to_string(*amount);
        if (!target->online) {
            if (*amount != 0) c->hotel.wallet.credit({.user_id = target->id, .currency = "credits", .amount = *amount});
            return tell(c, "commands.succes.cmd_credits.send", {{"%amount%", n}, {"%user%", name}});
        }
        if (*amount == 0) return tell(c, "commands.error.cmd_credits.invalid_amount");
        c->hotel.wallet.credit({.user_id = target->id, .currency = "credits", .amount = *amount},
                               [c, target = *target, n, name](const Result<wallet::Amount>&) {
            tell_given(c, target, "commands.generic.cmd_credits.received", "commands.succes.cmd_credits.send", {{"%amount%", n}, {"%user%", name}});
        });
    });
}

// :pixels user amount, as PixelCommand: duckets, to one online.
void pixels(const CallPtr& c) {
    c->taken();
    if (c->size() != 3) return tell(c, "commands.error.cmd_duckets.invalid_amount");
    const std::string name(c->word(1));
    const std::optional<int32_t> amount = java_int(c->word(2));
    c->hotel.users.get_user({.username = name, .online = true}, [c, name, amount](const Result<users::User>& target) {
        if (!target) return tell(c, "commands.error.cmd_duckets.user_offline", {{"%user%", name}});
        if (!amount || *amount == 0) return tell(c, "commands.error.cmd_duckets.invalid_amount");
        const std::string n = std::to_string(*amount);
        c->hotel.wallet.credit({.user_id = target->id, .currency = "0", .amount = *amount},
                               [c, target = *target, n, name](const Result<wallet::Amount>&) {
            tell_given(c, target, "commands.generic.cmd_duckets.received", "commands.succes.cmd_duckets.send", {{"%amount%", n}, {"%user%", name}});
        });
    });
}

// :points user amount [type], as PointsCommand: activity points of the type (seasonal.primary.type by default), to one online.
void points(const CallPtr& c) {
    c->taken();
    if (c->size() < 3) return tell(c, "commands.error.cmd_points.invalid_amount");
    const std::string name(c->word(1)), type_word(c->size() == 4 ? c->word(3) : "");
    const std::optional<int32_t> amount = java_int(c->word(2));
    c->hotel.users.get_user({.username = name, .online = true}, [c, name, amount, type_word](const Result<users::User>& target) {
        if (!target) return tell(c, "commands.error.cmd_points.user_offline", {{"%user%", name}});
        c->settings({"seasonal.primary.type", "seasonal.types"}, [c, name, amount, type_word, target = *target](const Values& s) {
            std::optional<int32_t> type = java_int(s.get("seasonal.primary.type", "0"));
            if (!type_word.empty()) {
                type = java_int(type_word);
                if (!type) {
                    return tell(c, "commands.error.cmd_points.invalid_type",
                                {{"%types%", replace(std::string(s.get("seasonal.types")), ";", ", ")}});
                }
            }
            if (!amount || *amount == 0) return tell(c, "commands.error.cmd_points.invalid_amount");
            const std::string n = std::to_string(*amount), type_name_key = "seasonal.name." + std::to_string(type.value_or(0));
            c->hotel.wallet.credit({.user_id = target.id, .currency = std::to_string(type.value_or(0)), .amount = *amount},
                                   [c, target, n, name, type_name_key](const Result<wallet::Amount>&) {
                with_texts(c, {type_name_key}, [c, target, n, name, type_name_key](const Values& t) {
                    tell_given(c, target, "commands.generic.cmd_points.received", "commands.succes.cmd_points.send",
                               {{"%amount%", n}, {"%user%", name}, {"%type%", std::string(t.get(type_name_key))}});
                });
            });
        });
    });
}

// :badge user code, as BadgeCommand: to anyone with an account, unless they have it.
void badge(const CallPtr& c) {
    c->taken();
    if (c->size() == 1) return tell(c, "commands.error.cmd_badge.forgot_username");
    if (c->size() == 2) return tell(c, "commands.error.cmd_badge.forgot_badge", {{"%user%", std::string(c->word(1))}});
    if (c->size() != 3) return;
    const std::string name(c->word(1)), code(c->word(2));
    c->hotel.users.get_user({.username = name}, [c, name, code](const Result<users::User>& target) {
        if (!target) return tell(c, "commands.error.cmd_badge.unknown_user");
        const bool online = target->online;
        const inventory::GiveBadge giving{.user_id = target->id, .code = code};
        c->hotel.inventory.give_badge(giving, [c, name, code, online](const Result<inventory::Given>& given) {
            if (!given) return;
            const std::vector<std::pair<std::string, std::string>> with = {{"%user%", name}, {"%badge%", code}};
            if (given->given) return tell(c, "commands.succes.cmd_badge.given", with);
            tell(c, online ? "commands.error.cmd_badge.already_owned" : "commands.error.cmd_badge.already_owns", with);
        });
    });
}

// ---- sanctions ----

// :mute user [seconds], as MuteCommand: hotel-wide, for ever by default.
void mute(const CallPtr& c) {
    c->taken();
    if (c->size() == 1) return tell(c, "commands.error.cmd_mute.not_specified");
    const std::string name(c->word(1)), seconds_word(c->size() == 3 ? c->word(2) : "");
    const bool timed = c->size() == 3;
    c->hotel.users.get_user({.username = name, .online = true}, [c, name, seconds_word, timed](const Result<users::User>& target) {
        if (!target) return tell(c, "commands.error.cmd_mute.not_found", {{"%user%", name}});
        if (target->id == c->user_id) return tell(c, "commands.error.cmd_mute.self");
        int32_t seconds = MUTE_FOR_EVER;
        if (timed) {
            const std::optional<int32_t> n = java_int(seconds_word);
            if (!n || *n <= 0) return tell(c, "commands.error.cmd_mute.time");
            seconds = *n;
        }
        c->hotel.moderation.mute({.user_id = target->id, .seconds = seconds}, [c, name](const Result<moderation::Done>&) {
            tell(c, "commands.succes.cmd_mute.muted", {{"%user%", name}});
        });
    });
}

// :unmute user, as UnmuteCommand.
void unmute(const CallPtr& c) {
    c->taken();
    if (c->size() == 1) return tell(c, "commands.error.cmd_unmute.not_specified");
    const std::string name(c->word(1));
    c->hotel.users.get_user({.username = name, .online = true}, [c, name](const Result<users::User>& target) {
        if (!target) return tell(c, "commands.error.cmd_unmute.not_found", {{"%user%", name}});
        c->hotel.moderation.unmute({.user_id = target->id}, [c, name](const Result<moderation::Unmuted>& unmuted) {
            const bool was_muted = unmuted && unmuted->was_muted;
            tell(c, was_muted ? "commands.succes.cmd_unmute" : "commands.error.cmd_unmute.not_muted", {{"%user%", name}});
        });
    });
}

// :kickall [message], as RoomKickCommand: everyone out of the room but the unkickable, the support staff and its owner; first, with
// a message, an alert to the room signed by the caller.
void kick_all(const CallPtr& c) {
    c->taken();
    if (!c->room_id) return;
    const std::string message = c->size() > 1 ? join(*c, 1) : "";
    with_caller(c, [c, message](const users::User& me) {
        if (!message.empty())
            c->hotel.rooms.room_alert(
                {.room_id = c->room_id, .text = message + "\r\n-" + me.username, .style = rooms::RoomAlert::Style::PLAIN});
        c->hotel.rooms.get_units({.room_id = c->room_id}, [c](const Result<rooms::Units>& units) {
            if (!units) return;
            for (const rooms::Unit& unit : units->units) {
                const int32_t id = unit.user_id;
                const users::HasPermission unkickable_asked{.user_id = id, .permission = "acc_unkickable"};
                c->hotel.users.has_permission(unkickable_asked, [c, id](const Result<users::Allowed>& unkickable) {
                    if (unkickable && unkickable->allowed) return;
                    const users::HasPermission support_asked{.user_id = id, .permission = "acc_supporttool"};
                    c->hotel.users.has_permission(support_asked, [c, id](const Result<users::Allowed>& support) {
                        if (support && support->allowed) return;
                        c->hotel.rooms.get_rights({.room_id = c->room_id, .user_id = id}, [c, id](const Result<rooms::Rights>& r) {
                            if (r && !r->owner) c->hotel.rooms.kick({.user_id = id});
                        });
                    });
                });
            }
        });
    });
}

// ---- the room ----

// :roomalert message, as RoomAlertCommand: a moderator's message to everyone in the room; with none, the line is said.
void room_alert(const CallPtr& c) {
    if (c->size() < 2 || !c->room_id) return c->said();
    c->taken();
    c->hotel.rooms.room_alert({.room_id = c->room_id, .text = join(*c, 1)});
}

// :roommute, as RoomMuteCommand: only those with rights are heard, or everyone again.
void room_mute(const CallPtr& c) {
    c->taken();
    if (!c->room_id) return;
    c->hotel.rooms.get_room({.room_id = c->room_id}, [c](const Result<rooms::Room>& room) {
        if (!room) return;
        const bool muted = !room->muted;
        c->hotel.rooms.set_room({.room_id = c->room_id, .muted = muted});
        tell(c, std::string("commands.succes.cmd_roommute.") + (muted ? "muted" : "unmuted"));
    });
}

// :setmax n, as SetMaxCommand: how many users the room lets in; a word that is not a number has the line said.
void set_max(const CallPtr& c) {
    if (c->size() < 2) {
        c->taken();
        return tell(c, "commands.error.cmd_setmax.forgot_number");
    }
    const std::optional<int32_t> max = java_int(c->word(1));
    if (!max) return c->said();
    c->taken();
    if (*max < 1 || *max > MAX_USERS_MAX) return tell(c, "commands.error.cmd_setmax.invalid_number");
    if (!c->room_id) return;
    c->hotel.rooms.set_room({.room_id = c->room_id, .users_max = *max});
    tell(c, "commands.success.cmd_setmax", {{"%value%", std::to_string(*max)}});
}

// :roomdance n, as RoomDanceCommand: everyone in the room dancing it (0 stops).
void room_dance(const CallPtr& c) {
    c->taken();
    if (c->size() != 2) return tell(c, "commands.error.cmd_danceall.no_dance");
    const std::optional<int32_t> dance = java_int(c->word(1));
    if (!dance) return tell(c, "commands.error.cmd_danceall.invalid_dance");
    if (*dance < 0 || *dance > 4) return tell(c, "commands.error.cmd_danceall.outside_bounds");
    c->hotel.rooms.get_units({.room_id = c->room_id}, [c, dance = *dance](const Result<rooms::Units>& units) {
        if (units)
            for (const rooms::Unit& unit : units->units) c->hotel.rooms.dance({.user_id = unit.user_id, .dance = dance});
    });
}

// :roomeffect n, as RoomEffectCommand: everyone in the room wearing the effect, for ever.
void room_effect(const CallPtr& c) {
    c->taken();
    if (c->size() < 2) return tell(c, "commands.error.cmd_roomeffect.no_effect");
    const std::optional<int32_t> effect = java_int(c->word(1));
    if (!effect) return tell(c, "commands.error.cmd_roomeffect.numbers_only");
    if (*effect < 0) return tell(c, "commands.error.cmd_roomeffect.positive");
    c->hotel.rooms.get_units({.room_id = c->room_id}, [c, effect = *effect](const Result<rooms::Units>& units) {
        if (units)
            for (const rooms::Unit& unit : units->units) c->hotel.rooms.give_effect({.user_id = unit.user_id, .effect = effect});
    });
}

// :summon user, as SummonCommand: out of their room and into the caller's, past its door.
void summon(const CallPtr& c) {
    c->taken();
    if (c->size() < 2) return tell(c, "commands.error.cmd_summon.forgot_username");
    const std::string name(c->word(1));
    with_caller(c, [c, name](const users::User& me) {
        c->hotel.users.get_user({.username = name, .online = true}, [c, name, me](const Result<users::User>& target) {
            if (!target) return tell(c, "commands.error.cmd_summon.not_found", {{"%user%", name}});
            if (me.username == target->username) return tell(c, "commands.generic.cmd_summon.self", {{"%user%", name}});
            if (me.room_id == target->room_id) return tell(c, "commands.generic.cmd_summon.same_room", {{"%user%", name}});
            if (!me.room_id) return;
            c->hotel.rooms.forward({.user_id = target->id, .room_id = me.room_id});
            tell(c, "commands.succes.cmd_summon.summoned", {{"%user%", name}});
            with_texts(c, {"commands.generic.cmd_summon.been_summoned"}, [c, target = *target, me](const Values& t) {
                const std::string summoned =
                    replace(std::string(t.get("commands.generic.cmd_summon.been_summoned")), "%user%", me.username);
                c->hotel.users.alert({.user_id = target.id, .text = summoned});
            });
        });
    });
}

// :say user message, as SayCommand: said by their avatar, to their room.
void say(const CallPtr& c) {
    c->taken();
    if (c->size() < 2) return tell(c, "commands.error.cmd_say.forgot_username");
    const std::string name(c->word(1)), message = c->size() > 2 ? join(*c, 2) : "";
    c->hotel.users.get_user({.username = name, .online = true}, [c, name, message](const Result<users::User>& target) {
        if (!target) return tell(c, "commands.error.cmd_say.user_not_found");
        if (!target->room_id) return tell(c, "commands.error.cmd_say.hotel_view", {{"%user%", name}});
        c->hotel.rooms.say({.user_id = target->id, .text = message});
        tell(c, "commands.succes.cmd_say", {{"%user%", name}, {"%message%", message}});
    });
}

// :freeze user, as FreezeCommand: they may not walk, or may again; both are told.
void freeze(const CallPtr& c) {
    c->taken();
    if (c->size() != 2) return tell(c, "commands.error.cmd_freeze.not_found", {{"%user%", ""}});
    const std::string name(c->word(1));
    c->hotel.users.get_user({.username = name, .online = true, .room_id = c->room_id}, [c, name](const Result<users::User>& target) {
        if (!target || !c->room_id) return tell(c, "commands.error.cmd_freeze.not_found", {{"%user%", name}});
        c->hotel.rooms.get_unit({.user_id = target->id}, [c, name, id = target->id](const Result<rooms::Unit>& unit) {
            if (!unit) return;
            const bool freezing = unit->can_walk;
            c->hotel.rooms.set_unit({.user_id = id, .can_walk = !freezing});
            const std::string to_them = freezing ? "commands.succes.cmd_freeze.frozen" : "commands.succes.cmd_freeze.unfrozen",
                              to_caller = freezing ? "commands.succes.cmd_freeze.user_frozen" : "commands.succes.cmd_freeze.user_unfrozen";
            with_texts(c, {to_them, to_caller}, [c, id, name, to_them, to_caller](const Values& t) {
                c->hotel.rooms.whisper({.user_id = id, .text = std::string(t.get(to_them)), .bubble = BUBBLE_ALERT});
                c->whisper(replace(std::string(t.get(to_caller)), "%user%", name), BUBBLE_ALERT);
            });
        });
    });
}

// :pull and :push, as PullCommand and PushCommand: the target walked to the tile in front of the caller (pull, from at most two
// tiles away) or one further on in the caller's direction (push, from right in front), and the caller says so.
void pull_or_push(const CallPtr& c, bool pull) {
    c->taken();
    if (c->size() != 2) return;
    const std::string cmd = pull ? "pull" : "push", name(c->word(1));
    const users::GetUser asked{.username = name, .online = true, .room_id = c->room_id};
    c->hotel.users.get_user(asked, [c, cmd, pull, name](const Result<users::User>& target) {
        if (!target || !c->room_id) return tell(c, "commands.error.cmd_" + cmd + ".not_found", {{"%user%", name}});
        if (target->id == c->user_id) return tell(c, "commands.error.cmd_" + cmd + "." + cmd + "_self");
        with_caller(c, [c, cmd, pull, name, target = *target](const users::User& me) {
            c->hotel.rooms.get_unit({.user_id = me.id}, [c, cmd, pull, name, target, me](const Result<rooms::Unit>& mine) {
                c->hotel.rooms.get_unit({.user_id = target.id}, [c, cmd, pull, name, target, me, mine](const Result<rooms::Unit>& theirs) {
                    if (!mine || !theirs) return;
                    constexpr int32_t DX[] = {0, 1, 1, 1, 0, -1, -1, -1}, DY[] = {-1, -1, 0, 1, 1, 1, 0, -1};
                    const int32_t r = mine->body_rotation & 7;
                    if (pull && (std::abs(theirs->x - mine->x) > 2 || std::abs(theirs->y - mine->y) > 2))
                        return tell(c, "commands.error.cmd_pull.cant_reach", {{"%user%", name}});
                    const int32_t fx = mine->x + DX[r], fy = mine->y + DY[r];
                    c->hotel.rooms.get_tile({.room_id = c->room_id, .x = fx, .y = fy}, [=](const Result<rooms::Tile>& front) {
                        if (!front || !front->exists || front->state != rooms::TileState::OPEN) return;
                        if (!pull && (fx != theirs->x || fy != theirs->y)) return tell(c, "commands.error.cmd_push.cant_reach", {{"%user%", name}});
                        const int32_t gx = pull ? fx : theirs->x + DX[r], gy = pull ? fy : theirs->y + DY[r];
                        const auto go = [=] {
                            c->hotel.rooms.get_room({.room_id = c->room_id}, [=](const Result<rooms::Room>& room) {
                                if (!room) return;
                                if (room->door_x == gx && room->door_y == gy) {
                                    return with_texts(c, {"commands.error.cmd_" + cmd + ".invalid"}, [=](const Values& t) {
                                        c->whisper(replace(std::string(t.get("commands.error.cmd_" + cmd + ".invalid")), "%username%", name));
                                    });
                                }
                                c->hotel.rooms.walk_to({.user_id = target.id, .x = gx, .y = gy});
                                const std::string key = "commands.succes.cmd_" + cmd + "." + cmd, gender(gender_key(me));
                                with_texts(c, {key, gender}, [=](const Values& t) {
                                    std::string text = replace(std::string(t.get(key)), "%user%", name);
                                    text = replace(std::move(text), "%gender_name%", std::string(t.get(gender)));
                                    c->hotel.rooms.say({.user_id = me.id, .text = std::move(text)});
                                });
                            });
                        };
                        if (pull) return go();
                        c->hotel.rooms.get_tile({.room_id = c->room_id, .x = gx, .y = gy}, [=](const Result<rooms::Tile>& further) {
                            if (further && further->exists && further->state == rooms::TileState::OPEN) go();
                        });
                    });
                });
            });
        });
    });
}
void pull(const CallPtr& c) { pull_or_push(c, true); }
void push(const CallPtr& c) { pull_or_push(c, false); }

// ---- the caller's avatar ----

// :mimic user, as MimicCommand: the caller dressed as they are, in the same room.
void mimic(const CallPtr& c) {
    c->taken();
    if (c->size() != 2) return tell(c, "commands.error.cmd_mimic.not_found", {{"%user%", ""}});
    const std::string name(c->word(1));
    c->hotel.users.get_user({.username = name, .online = true, .room_id = c->room_id}, [c, name](const Result<users::User>& target) {
        if (!target || !c->room_id) return tell(c, "commands.error.cmd_mimic.not_found", {{"%user%", ""}});
        if (target->id == c->user_id) return tell(c, "commands.error.cmd_mimic.not_self");
        const users::HasPermission theirs{.user_id = target->id, .permission = "acc_not_mimiced"};
        c->hotel.users.has_permission(theirs, [c, name, target = *target](const Result<users::Allowed>& them) {
            const bool protected_ = them && them->allowed;
            const users::HasPermission mine{.user_id = c->user_id, .permission = "acc_not_mimiced"};
            c->hotel.users.has_permission(mine, [c, name, target, protected_](const Result<users::Allowed>& me) {
                const bool me_too = me && me->allowed;
                const std::string gender(gender_key(target));
                const auto said = [&](std::string key) {
                    with_texts(c, {key, gender}, [c, key, gender, name](const Values& t) {
                        std::string text = replace(std::string(t.get(key)), "%user%", name);
                        c->whisper(replace(std::move(text), "%gender_name%", std::string(t.get(gender))), BUBBLE_ALERT);
                    });
                };
                if (protected_ && !me_too) return said("commands.error.cmd_mimic.blocked");
                c->hotel.users.set_look(
                    {.user_id = c->user_id, .look = target.look, .gender = target.gender, .told = users::SetLook::Told::USER_DATA});
                said("commands.succes.cmd_mimic.copied");
            });
        });
    });
}

// :faceless, as FacelessCommand: the caller's head (the hd part's colour 99999) without a face; said when it is already, or outside
// a room.
void faceless(const CallPtr& c) {
    if (!c->room_id) return c->said();
    c->hotel.users.get_user({.user_id = c->user_id}, [c](const Result<users::User>& me) {
        if (!me) return c->said();
        size_t start = 0;
        while (start <= me->look.size()) {
            const size_t end = std::min(me->look.find('.', start), me->look.size());
            const std::string part = me->look.substr(start, end - start);
            start = end + 1;
            if (!part.starts_with("hd")) continue;
            std::vector<std::string> head;
            for (size_t s = 0; s <= part.size();) {
                const size_t e = std::min(part.find('-', s), part.size());
                head.push_back(part.substr(s, e - s));
                s = e + 1;
            }
            if (head.size() < 3 || head[1] == "99999") return c->said();  // Arcturus throws, or breaks out and returns false
            c->taken();
            c->hotel.users.set_look({.user_id = c->user_id, .look = replace(me->look, part, "hd-99999-" + head[2])});
            return;
        }
        c->said();
    });
}

// :moonwalk, as MoonwalkCommand: the moonwalk effect on, or off, for club members in a room; the line said otherwise.
void moonwalk(const CallPtr& c) {
    if (!c->room_id) return c->said();
    c->hotel.users.get_user({.user_id = c->user_id}, [c](const Result<users::User>& me) {
        if (!me || !me->club) return c->said();
        c->taken();
        c->hotel.rooms.get_unit({.user_id = c->user_id}, [c](const Result<rooms::Unit>& unit) {
            if (unit) c->hotel.rooms.give_effect({.user_id = c->user_id, .effect = unit->effect == EFFECT_MOONWALK ? 0 : EFFECT_MOONWALK});
        });
    });
}

// :fastwalk [user], as FastwalkCommand: two tiles a step, or one again; said outside a room or for a user not in it.
void fast_walk(const CallPtr& c) {
    if (!c->room_id) return c->said();
    const auto toggle = [c](int32_t id) {
        c->hotel.rooms.get_unit({.user_id = id}, [c, id](const Result<rooms::Unit>& unit) {
            if (!unit) return c->said();
            c->taken();
            if (!unit->riding || id != c->user_id) c->hotel.rooms.set_unit({.user_id = id, .fast_walk = !unit->fast_walk});
        });
    };
    if (c->size() < 2) return toggle(c->user_id);
    const users::GetUser asked{.username = std::string(c->word(1)), .online = true, .room_id = c->room_id};
    c->hotel.users.get_user(asked, [c, toggle](const Result<users::User>& target) {
        if (!target) return c->said();
        toggle(target->id);
    });
}

// :teleport, as TeleportCommand: walking goes straight to the tile clicked, or no longer.
void teleport(const CallPtr& c) {
    c->taken();
    c->hotel.rooms.get_unit({.user_id = c->user_id}, [c](const Result<rooms::Unit>& unit) {
        if (!unit || unit->riding) return;
        c->hotel.rooms.set_unit({.user_id = c->user_id, .teleport = !unit->teleport});
        tell(c, unit->teleport ? "commands.succes.cmd_teleport.disabled" : "commands.succes.cmd_teleport.enabled");
    });
}

// :invisible, as InvisibleCommand: out of everyone's sight, or back at the door. Its whispers are in the caller's own bubble.
void invisible(const CallPtr& c) {
    c->taken();
    c->hotel.rooms.get_unit({.user_id = c->user_id}, [c](const Result<rooms::Unit>& unit) {
        if (!unit) return;
        const std::string key = unit->invisible ? "commands.succes.cmd_invisible.updated.back" : "commands.succes.cmd_invisible.updated";
        with_texts(c, {key}, [c, key, back = unit->invisible](const Values& t) {
            if (back) c->hotel.rooms.set_unit({.user_id = c->user_id, .invisible = false});
            c->whisper(t.get(key));
            if (!back) c->hotel.rooms.set_unit({.user_id = c->user_id, .invisible = true});
        });
    });
}

// :transform, as TransformCommand: with no pet named, the list of pets in the messages window (the hotel's pets are not listed
// yet: the title only); a pet named is not shown, as for one Arcturus does not know.
void transform(const CallPtr& c) {
    c->taken();
    if (c->size() != 1) return;
    with_texts(c, {"commands.generic.cmd_transform.title"}, [c](const Values& t) {
        c->hotel.users.show_messages({.user_id = c->user_id, .messages = {std::string(t.get("commands.generic.cmd_transform.title")) +
                                            "\r------------------------------------------------------------------------------\r"}});
    });
}

// ---- the table ----

// Each command's keys, as the base data's texts have them (commands.keys.cmd_*).
constexpr Keys<2> ALERT_KEYS{"alert", "warning"};
constexpr Keys<2> BADGE_KEYS{"badge", "givebadge"};
constexpr Keys<2> CREDITS_KEYS{"credits", "coins"};
constexpr Keys<3> DISCONNECT_KEYS{"dc", "disconnect", "kill"};
constexpr Keys<2> FACELESS_KEYS{"faceless", "face"};
constexpr Keys<2> FASTWALK_KEYS{"fastwalk", "supersonic"};
constexpr Keys<1> FREEZE_KEYS{"freeze"};
constexpr Keys<2> HA_KEYS{"hotelalert", "ha"};
constexpr Keys<2> INVISIBLE_KEYS{"invisible", "hideme"};
constexpr Keys<2> MIMIC_KEYS{"mimic", "copy"};
constexpr Keys<3> MOONWALK_KEYS{"moonwalk", "mj", "moon_walk"};
constexpr Keys<2> MUTE_KEYS{"mute", "shutup"};
constexpr Keys<2> DUCKETS_KEYS{"pixels", "duckets"};
constexpr Keys<2> POINTS_KEYS{"diamonds", "points"};
constexpr Keys<1> PULL_KEYS{"pull"};
constexpr Keys<1> PUSH_KEYS{"push"};
constexpr Keys<3> ROOM_ALERT_KEYS{"roomalert", "room_alert", "ra"};
constexpr Keys<3> DANCE_ALL_KEYS{"danceall", "room_dance", "roomdance"};
constexpr Keys<2> ROOM_EFFECT_KEYS{"roomeffect", "room_effect"};
constexpr Keys<4> KICK_ALL_KEYS{"room_kick", "kickall", "roomkick", "kick_all"};
constexpr Keys<2> ROOM_MUTE_KEYS{"roommute", "room_mute"};
constexpr Keys<2> SAY_KEYS{"say", "makesay"};
constexpr Keys<2> SET_MAX_KEYS{"setmax", "set_max"};
constexpr Keys<2> STAFF_ONLINE_KEYS{"staffonline", "staffs"};
constexpr Keys<1> SUMMON_KEYS{"summon"};
constexpr Keys<2> TELEPORT_KEYS{"tele", "teleport"};
constexpr Keys<2> TRANSFORM_KEYS{"transform", "becomepet"};
constexpr Keys<1> UNMUTE_KEYS{"unmute"};
constexpr Keys<2> USER_INFO_KEYS{"userinfo", "user_info"};

// In Arcturus's CommandHandler order.
constexpr Command STAFF_COMMANDS[] = {
    {"cmd_alert", STAFF, ALERT_KEYS, alert},
    {"cmd_badge", STAFF, BADGE_KEYS, badge},
    {"cmd_credits", STAFF, CREDITS_KEYS, credits},
    {"cmd_disconnect", STAFF, DISCONNECT_KEYS, disconnect},
    {"cmd_faceless", STAFF, FACELESS_KEYS, faceless},
    {"cmd_fastwalk", STAFF, FASTWALK_KEYS, fast_walk},
    {"cmd_freeze", STAFF, FREEZE_KEYS, freeze},
    {"cmd_ha", STAFF, HA_KEYS, hotel_alert},
    {"cmd_invisible", STAFF, INVISIBLE_KEYS, invisible},
    {"cmd_mimic", STAFF, MIMIC_KEYS, mimic},
    {"cmd_moonwalk", STAFF, MOONWALK_KEYS, moonwalk},
    {"cmd_mute", STAFF, MUTE_KEYS, mute},
    {"cmd_duckets", STAFF, DUCKETS_KEYS, pixels},
    {"cmd_points", STAFF, POINTS_KEYS, points},
    {"cmd_pull", STAFF, PULL_KEYS, pull},
    {"cmd_push", STAFF, PUSH_KEYS, push},
    {"cmd_roomalert", STAFF, ROOM_ALERT_KEYS, room_alert},
    {"cmd_danceall", STAFF, DANCE_ALL_KEYS, room_dance},
    {"cmd_roomeffect", STAFF, ROOM_EFFECT_KEYS, room_effect},
    {"cmd_kickall", STAFF, KICK_ALL_KEYS, kick_all},
    {"cmd_roommute", STAFF, ROOM_MUTE_KEYS, room_mute},
    {"cmd_say", STAFF, SAY_KEYS, say},
    {"cmd_setmax", STAFF, SET_MAX_KEYS, set_max},
    {"cmd_staffonline", STAFF, STAFF_ONLINE_KEYS, staff_online},
    {"cmd_summon", STAFF, SUMMON_KEYS, summon},
    {"cmd_teleport", STAFF, TELEPORT_KEYS, teleport},
    {"cmd_transform", STAFF, TRANSFORM_KEYS, transform},
    {"cmd_unmute", STAFF, UNMUTE_KEYS, unmute},
    {"cmd_userinfo", STAFF, USER_INFO_KEYS, user_info},
};

}  // namespace

hotel::api::Grants staff_grants() {
    hotel::api::Grants g = commands::member_grants();
    g.allow<rooms::GetUnits, rooms::Kick, rooms::Forward, rooms::RoomAlert, rooms::Dance, rooms::SetUnit, rooms::Say, rooms::WalkTo>();
    g.allow<users::AlertAll, users::Disconnect, users::ListOnline, users::SetLook, users::Describe>();
    g.allow<inventory::GiveBadge>();
    g.module<wallet::Api>().module<moderation::Api>();
    return g;
}

void add_staff_commands(commands::Commands& commands) {
    for (const Command& command : STAFF_COMMANDS) commands.add(command);
}

std::unique_ptr<commands::Commands> start(hotel::api::Api& api, hotel::api::Local::Runs runs) {
    auto made = std::make_unique<commands::Commands>(
        api, hotel::api::Local::Options{.runs = runs, .name = "staff commands", .stack_bytes = 12 * 1024, .grants = staff_grants()});
    add_staff_commands(*made);
    return made;
}

}  // namespace staff
