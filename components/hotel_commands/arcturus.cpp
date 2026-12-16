// Arcturus Morningstar's chat commands (Arcturus-Community's habbohotel/commands), as rows of the command table: what each says
// and does, the texts it says it with (emulator_texts, read when the command runs), and who may use it (the base data's permissions
// table, a column per command). Each asks the hotel what it needs through the API, decides whether it takes the line (Arcturus's
// handle returning true) or has it said, and then does what it does: what needs texts waits for them, all at once, so it goes out
// in Arcturus's order.
#include <algorithm>
#include <array>
#include <chrono>
#include <charconv>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "commands.hpp"

namespace commands {

namespace {

using CallPtr = std::shared_ptr<Call>;

constexpr std::string_view NAME = "esp32-hotel";  // what :about calls the hotel (Arcturus's Emulator.version)
constexpr int32_t EFFECT_HABNAM = 140;
constexpr int64_t HABNAM_S = 30;
constexpr int32_t MANY_USERS = 10;  // :empty's warning is an alert in a room with more than this many users, a whisper otherwise
constexpr int32_t RIGHTS_GROUP_ADMIN = 3;

// Effects only some ranks may put on by command (Arcturus's special_enables: effect id, the lowest rank).
constexpr std::pair<int32_t, int32_t> SPECIAL_ENABLES[] = {{102, 5}, {178, 5}, {136, 5}};
bool effect_blocked(int32_t effect, int32_t rank) {
    return std::ranges::any_of(SPECIAL_ENABLES, [&](const auto& e) { return e.first == effect && rank < e.second; });
}

const auto STARTED = std::chrono::steady_clock::now();  // :about's uptime: since the commands started with the hotel

// Java's Short.valueOf.
std::optional<int16_t> java_short(std::string_view s) {
    const std::optional<int32_t> n = java_int(s);
    if (!n || *n < INT16_MIN || *n > INT16_MAX) return std::nullopt;
    return int16_t(*n);
}

// Java's Double.toString, for the heights a room has: the shortest digits that read back, with ".0" when whole.
std::string java_double(double d) {
    char buf[32];
    const auto [end, ec] = std::to_chars(buf, buf + sizeof buf, d);
    std::string s(buf, ec == std::errc{} ? end : buf);
    if (s.find_first_of(".en") == std::string::npos) s += ".0";
    return s;
}

// The tile in front of x, y facing rotation (Arcturus's getTileInFront), steps tiles on.
std::pair<int32_t, int32_t> in_front(int32_t x, int32_t y, int32_t rotation, int32_t steps) {
    constexpr int32_t DX[] = {0, 1, 1, 1, 0, -1, -1, -1}, DY[] = {-1, -1, 0, 1, 1, 1, 0, -1};
    return {x + DX[rotation & 7] * steps, y + DY[rotation & 7] * steps};
}

// ---- for everyone ----

// :about, as Arcturus's AboutCommand: the hotel and how it is doing, in an alert, and the credits in the client's messages window.
void about(const CallPtr& c) {
    c->taken();
    c->hotel.users.count_online({}, [c](const Result<users::Count>& users_online) {
        const int32_t online = users_online ? users_online->count : 0;
        c->hotel.rooms.count_active({}, [c, online](const Result<rooms::Count>& active) {
            const int32_t rooms = active ? active->count : 0;
            const int64_t seconds = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - STARTED).count();
            const int64_t day = seconds / 86400, hours = seconds / 3600 - day * 24, minute = seconds / 60 - seconds / 3600 * 60,
                          second = seconds - seconds / 60 * 60;
            const auto unit = [](int64_t n, const char* one, const char* many) { return std::to_string(n) + (n > 1 ? many : one); };
            std::string message = "<b>" + std::string(NAME) + "</b>\r\n";
            message += "<b>Hotel Statistics</b>\r- Online Users: " + std::to_string(online) + "\r- Active Rooms: " + std::to_string(rooms) +
                       "\r\n<b>Server Statistics</b>\r- Uptime: " + unit(day, " day, ", " days, ") + unit(hours, " hour, ", " hours, ") +
                       unit(minute, " minute, ", " minutes, ") + unit(second, " second!", " seconds!") + "\r\n";
            message += "\r<b>Answers Nitro as Arcturus Morningstar does.</b>";
            c->alert(message);
            c->hotel.users.show_messages(
                {.user_id = c->user_id, .messages = {std::string(NAME) + " answers Nitro as Arcturus Morningstar (Arcturus-Community) does."}});
        });
    });
}

// :arcturus, as ArcturusCommand: what the hotel runs on.
void arcturus(const CallPtr& c) {
    c->taken();
    c->whisper(std::string(NAME) + " answers Nitro as Arcturus Morningstar does.", BUBBLE_ALERT);
}

// :plugins, as PluginsCommand: the plugins loaded, in an alert (commands.plugins.oldstyle is off). The hotel's are compiled in.
void plugins(const CallPtr& c) {
    c->taken();
    c->alert("Plugins (0)\r");
}

// :sit and :stand, as SitCommand and StandCommand: not on a horse.
void sit(const CallPtr& c) {
    c->taken();
    c->hotel.rooms.get_unit({.user_id = c->user_id}, [c](const Result<rooms::Unit>& u) {
        if (u && !u->riding) c->hotel.rooms.sit({.user_id = c->user_id});
    });
}

void stand(const CallPtr& c) {
    c->taken();
    c->hotel.rooms.get_unit({.user_id = c->user_id}, [c](const Result<rooms::Unit>& u) {
        if (u && !u->riding) c->hotel.rooms.stand({.user_id = c->user_id});
    });
}

// :lay's tiles in front, from the i-th: each open, the user lies down; one not, the line is said.
void lay_step(const CallPtr& c, const rooms::Unit& u, int32_t rotation, int32_t i) {
    if (i > 3) {
        c->hotel.rooms.lie({.user_id = c->user_id});
        return c->taken();
    }
    const auto [x, y] = in_front(u.x, u.y, rotation, i);
    c->hotel.rooms.get_tile({.room_id = u.room_id, .x = x, .y = y}, [c, u, rotation, i](const Result<rooms::Tile>& t) {
        if (!t || !t->exists || t->state != rooms::TileState::OPEN) return c->said();
        lay_step(c, u, rotation, i + 1);
    });
}

// :lay, as LayCommand: the user's status sent again where they are (Arcturus's updateHabbo), then, on a straight rotation, lying
// down when the three tiles in front are open; when they are not, the line is said.
void lay(const CallPtr& c) {
    c->hotel.rooms.get_unit({.user_id = c->user_id}, [c](const Result<rooms::Unit>& u) {
        if (!u || !u->can_force_posture) return c->taken();
        c->hotel.rooms.refresh_status({.user_id = c->user_id});
        const int32_t rotation = u->body_rotation - u->body_rotation % 2;
        c->hotel.rooms.set_body_rotation({.user_id = c->user_id, .rotation = rotation});
        lay_step(c, *u, rotation, 1);
    });
}

// :habnam, as HabnamCommand: the club's dance, for 30 seconds; without the club, the line is said.
void habnam(const CallPtr& c) {
    c->hotel.users.get_user({.user_id = c->user_id}, [c](const Result<users::User>& u) {
        if (!u || !u->club) return c->said();
        c->taken();
        c->hotel.rooms.give_effect({.user_id = c->user_id, .effect = EFFECT_HABNAM, .seconds = HABNAM_S});
    });
}

// :mutebots and :mutepets, as MuteBotsCommand and MutePetsCommand: bots' (pets') chat not heard, or heard again.
void mute_bots(const CallPtr& c) {
    c->taken();
    c->texts({"commands.succes.cmd_mute_bots.ignored", "commands.succes.cmd_mute_bots.unignored"}, [c](const Values& t) {
        c->hotel.users.get_user({.user_id = c->user_id}, [c, t](const Result<users::User>& u) {
            if (!u) return;
            const bool ignore = !u->ignore_bots;
            c->hotel.users.set_user({.user_id = c->user_id, .ignore_bots = ignore});
            c->whisper(t.get(ignore ? "commands.succes.cmd_mute_bots.ignored" : "commands.succes.cmd_mute_bots.unignored"), BUBBLE_ALERT);
        });
    });
}

void mute_pets(const CallPtr& c) {
    c->taken();
    c->texts({"commands.succes.cmd_mute_pets.ignored", "commands.succes.cmd_mute_pets.unignored"}, [c](const Values& t) {
        c->hotel.users.get_user({.user_id = c->user_id}, [c, t](const Result<users::User>& u) {
            if (!u) return;
            const bool ignore = !u->ignore_pets;
            c->hotel.users.set_user({.user_id = c->user_id, .ignore_pets = ignore});
            c->whisper(t.get(ignore ? "commands.succes.cmd_mute_pets.ignored" : "commands.succes.cmd_mute_pets.unignored"), BUBBLE_ALERT);
        });
    });
}

// ---- for members ----


// :commands, as CommandsCommand: those the user's rank may use (with a permission), from every client that serves commands, by their
// permission, in the messages window.
void list_commands(const CallPtr& c) {
    c->taken();
    c->hotel.commands.available({.user_id = c->user_id}, [c](const Result<api::commands::Commands>& listed) {
        std::vector<std::string> mine;
        if (listed)
            for (const api::commands::Command& l : listed->commands) mine.push_back(l.permission);
        const auto lower = [](char ch) { return char(std::tolower(static_cast<unsigned char>(ch))); };
        std::ranges::stable_sort(mine, [&](const std::string& a, const std::string& b) {  // compareToIgnoreCase
            return std::ranges::lexicographical_compare(a, b, {}, lower, lower);
        });
        std::vector<std::string> keys{"commands.generic.cmd_commands.text"};
        for (const std::string& permission : mine) keys.push_back("commands.description." + permission);
        c->texts(keys, [c, keys, n = mine.size()](const Values& t) {
            std::string message = std::string(t.get(keys[0])) + "(" + std::to_string(n) + "):\r\n";
            for (size_t i = 1; i < keys.size(); i++) message += std::string(t.get(keys[i], keys[i])) + "\r";
            c->hotel.users.show_messages({.user_id = c->user_id, .messages = {message}});
        });
    });
}

constexpr std::string_view ROTATIONS[] = {"NORTH", "NORTH_EAST", "EAST", "SOUTH_EAST", "SOUTH", "SOUTH_WEST", "WEST", "NORTH_WEST"};
constexpr std::string_view TILE_STATES[] = {"OPEN", "BLOCKED", "SIT", "LAY", "INVALID"};

// :coords [x y], as CoordsCommand: where the user is, or about a tile, in an alert. A word that is no number: the line is said.
void coords(const CallPtr& c) {
    if (c->size() == 1) {
        c->hotel.rooms.get_unit({.user_id = c->user_id}, [c](const Result<rooms::Unit>& u) {
            if (!u) return c->said();
            c->hotel.rooms.get_tile({.room_id = u->room_id, .x = u->x, .y = u->y}, [c, u = *u](const Result<rooms::Tile>& t) {
                if (!t) return c->said();
                c->taken();
                const auto rotation = [](int32_t r) { return std::string(ROTATIONS[r & 7]) + "-" + std::to_string(r & 7); };
                const std::string z = u.sitting ? java_double(u.sit_height) : java_double(u.z);
                const std::string state(TILE_STATES[size_t(t->state)]);
                const std::string head = rotation(u.head_rotation), body = rotation(u.body_rotation);
                const std::string relative = std::to_string(t->relative_height), stack = java_double(t->stack_height);
                const bool open = t->state == rooms::TileState::OPEN, sits = u.sitting;
                c->texts({"commands.generic.cmd_coords.title", "generic.rotation.head", "generic.rotation.body", "generic.sitting",
                                "generic.yes", "generic.no"},
                               [=](const Values& tx) {
                                   c->alert(std::string(tx.get("commands.generic.cmd_coords.title")) + "\r\nx: " +
                                                                  std::to_string(u.x) + "\ry: " + std::to_string(u.y) + "\rz: " + z + "\r" +
                                                                  std::string(tx.get("generic.rotation.head")) + ": " + head + "\r" +
                                                                  std::string(tx.get("generic.rotation.body")) + ": " + body + "\r" +
                                                                  std::string(tx.get("generic.sitting")) + ": " +
                                                                  std::string(tx.get(sits ? "generic.yes" : "generic.no")) + "\rTile State: " +
                                                                  state + "\rTile Walkable: " + (open ? "true" : "false") +
                                                                  "\rTile relative height: " + relative + "\rTile stack height: " + stack);
                               });
            });
        });
        return;
    }
    const std::optional<int16_t> x = java_short(c->word(1)), y = java_short(c->word(2));
    if (!x || !y) return c->said();  // Short.valueOf throws
    c->hotel.rooms.get_tile({.room_id = c->room_id, .x = *x, .y = *y}, [c, x = *x, y = *y](const Result<rooms::Tile>& t) {
        if (!t) return c->said();
        c->taken();
        if (!t->exists) {
            return c->texts({"generic.tile.not.exists"}, [c](const Values& tx) { c->whisper(tx.get("generic.tile.not.exists")); });
        }
        const bool open = t->state == rooms::TileState::OPEN;
        const std::string message = "\r\nx: " + std::to_string(x) + "\ry: " + std::to_string(y) + "\rz: " + std::to_string(t->height) +
                                    "\rTile State: " + std::string(TILE_STATES[size_t(t->state)]) + "\rTile Relative Height: " +
                                    std::to_string(t->relative_height) + "\rTile Stack Height: " + java_double(t->stack_height) +
                                    "\rTile Walkable: " + (open ? "Yes" : "No") + "\r";
        c->texts({"commands.generic.cmd_coords.title"},
                       [c, message](const Values& tx) { c->alert(std::string(tx.get("commands.generic.cmd_coords.title")) + message); });
    });
}

// The handler's next step, with rights in the room (Arcturus's hasRights); without, the line is said.
template <typename F>
void with_rights(const CallPtr& c, F then) {
    c->hotel.rooms.get_rights({.room_id = c->room_id, .user_id = c->user_id}, [c, then](const Result<rooms::Rights>& r) {
        if (!r || !r->rights) return c->said();
        c->taken();
        then();
    });
}

// :diagonal, as DiagonalCommand: with rights, units no longer step diagonally, or do again; without, the line is said.
void diagonal(const CallPtr& c) {
    with_rights(c, [c] {
        c->texts({"commands.succes.cmd_diagonal.disabled", "commands.succes.cmd_diagonal.enabled"}, [c](const Values& t) {
            c->hotel.rooms.get_room({.room_id = c->room_id}, [c, t](const Result<rooms::Room>& room) {
                if (!room) return;
                const bool diagonal = !room->move_diagonally;
                c->hotel.rooms.set_room({.room_id = c->room_id, .move_diagonally = diagonal});
                c->whisper(t.get(diagonal ? "commands.succes.cmd_diagonal.enabled" : "commands.succes.cmd_diagonal.disabled"), BUBBLE_ALERT);
            });
        });
    });
}

// :enable <effect> [user], as EnableCommand: the effect on oneself, or on someone in the room with acc_enable_others; not on a horse,
// nor an effect the rank is below (special_enables). An effect that is no number: the line is said.
void enable(const CallPtr& c) {
    if (c->size() < 2) return c->taken();
    const std::optional<int32_t> effect = java_int(c->word(1));
    if (!effect) return c->said();
    c->taken();
    const auto give = [c, effect = *effect](const users::User& target) {
        c->hotel.rooms.get_unit({.user_id = target.id}, [c, effect, rank = target.rank, id = target.id](const Result<rooms::Unit>& unit) {
            if (!unit || unit->riding) return;
            if (effect_blocked(effect, rank)) {
                return c->texts({"commands.error.cmd_enable.not_allowed"},
                                      [c](const Values& t) { c->whisper(t.get("commands.error.cmd_enable.not_allowed"), BUBBLE_ALERT); });
            }
            c->hotel.rooms.give_effect({.user_id = id, .effect = effect});
        });
    };
    if (c->size() != 3) {
        c->hotel.users.get_user({.user_id = c->user_id}, [give](const Result<users::User>& me) {
            if (me) give(*me);
        });
        return;
    }
    const users::GetUser named{.username = std::string(c->word(2)), .online = true, .room_id = c->room_id};
    c->hotel.users.get_user(named, [c, give](const Result<users::User>& target) {
        if (!target) return;
        if (target->id == c->user_id) return give(*target);
        const users::HasPermission others{.user_id = c->user_id, .permission = "acc_enable_others"};
        c->hotel.users.has_permission(others, [give, target = *target](const Result<users::Allowed>& may) {
            if (may && may->allowed) give(target);
        });
    });
}

// :speed <speed>, as SetSpeedCommand: with rights, the room's roller speed, from -1 to hotel.rollers.speed.maximum; without, the line is
// said.
void set_speed(const CallPtr& c) {
    with_rights(c, [c] {
        const std::optional<int32_t> speed = java_int(c->word(1));
        c->settings({"hotel.rollers.speed.maximum"}, [c, speed](const Values& settings) {
            const int32_t max = java_int(settings.get("hotel.rollers.speed.maximum")).value_or(0);
            c->texts({"commands.error.cmd_setspeed.invalid_amount", "commands.error.cmd_setspeed.bounds", "commands.succes.cmd_setspeed"},
                           [c, speed, max](const Values& t) {
                               if (!speed) return c->whisper(t.get("commands.error.cmd_setspeed.invalid_amount"), BUBBLE_ALERT);
                               if (*speed < -1 || *speed > max) return c->whisper(t.get("commands.error.cmd_setspeed.bounds"), BUBBLE_ALERT);
                               c->hotel.rooms.get_room({.room_id = c->room_id}, [c, speed, t](const Result<rooms::Room>& room) {
                                   if (!room) return;
                                   c->hotel.rooms.set_room({.room_id = c->room_id, .roller_speed = *speed});
                                   c->whisper(replace(replace(std::string(t.get("commands.succes.cmd_setspeed")), "%oldspeed%",
                                                                    std::to_string(room->roller_speed)),
                                                            "%newspeed%", std::to_string(*speed)), BUBBLE_ALERT);
                               });
                           });
        });
    });
}

// :tradelock <user> <Yes|No>, as AllowTradingCommand: whether the user may trade. Anyone online is told (UserPerks); anyone else is
// changed all the same.
void allow_trading(const CallPtr& c) {
    c->taken();
    c->texts({"commands.error.cmd_allow_trading.forgot_username", "commands.error.cmd_allow_trading.forgot_trade", "generic.yes",
                    "generic.no", "commands.succes.cmd_allow_trading.enabled", "commands.succes.cmd_allow_trading.disabled",
                    "commands.error.cmd_allow_trading.user_not_found", "commands.error.cmd_allow_trading.incorrect_setting"},
                   [c](const Values& t) {
                       const std::string name(c->word(1)), option(c->word(2));
                       const auto text = [&t, name](const char* key) { return replace(std::string(t.get(key)), "%username%", name); };
                       if (c->size() == 1) return c->whisper(t.get("commands.error.cmd_allow_trading.forgot_username"));
                       if (c->size() == 2) return c->whisper(text("commands.error.cmd_allow_trading.forgot_trade"));
                       const std::string yes(t.get("generic.yes")), no(t.get("generic.no"));
                       if (!iequals(option, yes) && !iequals(option, no)) {
                           std::string message = replace(text("commands.error.cmd_allow_trading.incorrect_setting"), "%enabled%", yes);
                           return c->whisper(replace(std::move(message), "%disabled%", no));
                       }
                       const bool enabled = iequals(option, yes);
                       const std::string done = text(enabled ? "commands.succes.cmd_allow_trading.enabled" : "commands.succes.cmd_allow_trading.disabled");
                       const std::string missing = text("commands.error.cmd_allow_trading.user_not_found");
                       const auto change = [c, enabled, done](const users::User& target) {
                           c->hotel.users.set_user({.user_id = target.id, .can_trade = enabled});
                           c->whisper(done);
                           if (target.online) c->hotel.users.send_perks({.user_id = target.id});
                       };
                       // The one online first, as Arcturus's getHabbo; then whoever has the name.
                       const users::GetUser online_named{.username = name, .online = true};
                       c->hotel.users.get_user(online_named, [c, name, change, missing](const Result<users::User>& online) {
                           if (online) return change(*online);
                           c->hotel.users.get_user({.username = name}, [c, change, missing](const Result<users::User>& anyone) {
                               if (anyone) return change(*anyone);
                               c->whisper(missing);
                           });
                       });
                   });
}

// :hidewired, as HideWiredCommand: the room's owner hides its wired, or shows it again; anyone else is told they may not.
void hide(const CallPtr& c) {
    c->taken();
    c->texts({"commands.succes.cmd_hidewired.hidden", "commands.succes.cmd_hidewired.shown", "commands.errors.cmd_hidewired.permission"},
                   [c](const Values& t) {
                       c->hotel.rooms.get_rights({.room_id = c->room_id, .user_id = c->user_id}, [c, t](const Result<rooms::Rights>& r) {
                           if (!r || !r->owner) return c->whisper(t.get("commands.errors.cmd_hidewired.permission"));
                           c->hotel.rooms.get_room({.room_id = c->room_id}, [c, t](const Result<rooms::Room>& room) {
                               if (!room) return;
                               const bool hidden = !room->hide_wired;
                               c->hotel.rooms.set_room({.room_id = c->room_id, .hide_wired = hidden});
                               c->whisper(t.get(hidden ? "commands.succes.cmd_hidewired.hidden" : "commands.succes.cmd_hidewired.shown"));
                           });
                       });
                   });
}

// :bots, as BotsCommand: with rights, the room's bots in an alert; without, the line is said.
void bots(const CallPtr& c) {
    with_rights(c, [c] {
        c->texts({"total", "generic.bot.name", "generic.bot.id"}, [c](const Values& t) {
            c->hotel.bots.get_room_bots({.room_id = c->room_id}, [c, t](const Result<bots::Bots>& found) {
                const std::vector<bots::Bot> bots = found ? found->bots : std::vector<bots::Bot>();
                std::string message = std::string(t.get("total")) + ": " + std::to_string(bots.size());
                for (const bots::Bot& b : bots)
                    message += "\r<b>" + std::string(t.get("generic.bot.name")) + "</b>: " + b.name + " <b>" + std::string(t.get("generic.bot.id")) +
                               "</b>: " + std::to_string(b.id);
                c->alert(message);
            });
        });
    });
}

// Arcturus's ejectAll: every item (but stickies, and but the keeper's own) back to its owner, who is then shown them all as new.
void eject_items(const CallPtr& c, int32_t keeper) {
    c->hotel.rooms.get_items({.room_id = c->room_id}, [c, keeper](const Result<rooms::Items>& items) {
        if (!items) return;
        std::vector<std::pair<int32_t, std::vector<int32_t>>> by_owner;
        for (const rooms::Item& item : items->items) {
            if ((keeper && item.owner_id == keeper) || item.interaction == "postit") continue;
            auto it = std::ranges::find(by_owner, item.owner_id, &std::pair<int32_t, std::vector<int32_t>>::first);
            if (it == by_owner.end()) it = by_owner.insert(by_owner.end(), {item.owner_id, {}});
            it->second.push_back(item.id);
        }
        for (const auto& [owner_id, ids] : by_owner) {
            for (const int32_t id : ids) c->hotel.rooms.pick_up({.room_id = c->room_id, .item_id = id});
            c->hotel.inventory.notify_new({.user_id = owner_id, .item_ids = ids});  // nowhere when they are offline
        }
    });
}

// :pickall, as PickallCommand: the room's owner picks up everything in it; anyone else, their own furniture in it (which Arcturus
// shows them as new before it is picked up).
void pick_all(const CallPtr& c) {
    c->taken();
    c->hotel.rooms.get_rights({.room_id = c->room_id, .user_id = c->user_id}, [c](const Result<rooms::Rights>& r) {
        if (r && r->owner) return eject_items(c, 0);
        c->hotel.rooms.get_items({.room_id = c->room_id}, [c](const Result<rooms::Items>& items) {
            std::vector<int32_t> mine;
            if (items)
                for (const rooms::Item& item : items->items)
                    if (item.owner_id == c->user_id) mine.push_back(item.id);
            c->hotel.inventory.notify_new({.user_id = c->user_id, .item_ids = mine});
            for (const int32_t id : mine) c->hotel.rooms.pick_up({.room_id = c->room_id, .item_id = id});
        });
    });
}

// :ejectall, as EjectAllCommand: the room's owner (or its group's admin) sends everyone else's furniture back to them.
void eject_all_items(const CallPtr& c) {
    c->taken();
    c->hotel.rooms.get_rights({.room_id = c->room_id, .user_id = c->user_id}, [c](const Result<rooms::Rights>& r) {
        if (r && (r->owner || r->group_rights >= RIGHTS_GROUP_ADMIN)) eject_items(c, c->user_id);
    });
}

// What :empty, :emptybots and :emptypets empty.
enum class Emptied { Items, Bots, Pets };

// EmptyInventoryCommand and its bots' and pets' kin: without "Yes" (exactly, as Arcturus compares it), a warning; with it, the user's
// own inventory (or, with acc_empty_others, the one named's) is emptied, and they are shown it empty.
void empty(const CallPtr& c, Emptied what) {
    c->taken();
    const std::string name = what == Emptied::Items ? "cmd_empty" : what == Emptied::Bots ? "cmd_empty_bots" : "cmd_empty_pets";
    const std::string verify = "commands.succes." + name + ".verify", cleared = "commands.succes." + name + ".cleared",
                      error = "commands.error." + name;
    c->texts({"generic.yes", verify, cleared, error}, [c, what, verify, cleared, error](const Values& t) {
        const std::string yes(t.get("generic.yes"));
        const size_t n = c->size();
        const bool warn = what == Emptied::Items ? n == 1 || (n == 2 && c->word(1) != yes) : n == 1 || (n >= 2 && c->word(1) != yes);
        if (warn) {
            const std::string message = replace(std::string(t.get(verify)), "%generic.yes%", yes);
            c->hotel.rooms.get_room({.room_id = c->room_id}, [c, message](const Result<rooms::Room>& room) {
                if (room && room->user_count > MANY_USERS) c->alert(message);
                else c->whisper(message, BUBBLE_ALERT);
            });
            return;
        }
        if (n < 2 || !iequals(c->word(1), yes)) return;
        const std::string done = std::string(t.get(cleared)), missing = std::string(t.get(error));
        const auto clear = [c, what, done](const users::User& target) {
            if (what == Emptied::Items) {
                c->hotel.inventory.empty_items({.user_id = target.id});
                c->hotel.inventory.refresh({.user_id = target.id});
                // As Arcturus: the user's own furniture, shown to the target.
                c->hotel.inventory.show_items({.to_user = target.id, .of_user = c->user_id});
            } else if (what == Emptied::Bots) {
                c->hotel.bots.empty_inventory({.user_id = target.id});
                c->hotel.inventory.refresh({.user_id = target.id});
                c->hotel.bots.show_inventory({.user_id = target.id});
            } else {
                c->hotel.pets.empty_inventory({.user_id = target.id});
                c->hotel.inventory.refresh({.user_id = target.id});
                c->hotel.pets.show_inventory({.user_id = target.id});
            }
            c->whisper(replace(done, "%username%", target.username), BUBBLE_ALERT);
        };
        const auto self = [c, clear, missing] {
            c->hotel.users.get_user({.user_id = c->user_id}, [c, clear, missing](const Result<users::User>& me) {
                if (me) clear(*me);
                else c->whisper(missing, BUBBLE_ALERT);
            });
        };
        if (n != 3) return self();
        const users::HasPermission others_asked{.user_id = c->user_id, .permission = "acc_empty_others"};
        c->hotel.users.has_permission(others_asked, [c, clear, missing, self](const Result<users::Allowed>& others) {
            if (!others || !others->allowed) return self();
            const users::GetUser named{.username = std::string(c->word(2)), .online = true};
            c->hotel.users.get_user(named, [c, clear, missing](const Result<users::User>& target) {
                if (target) clear(*target);
                else c->whisper(missing, BUBBLE_ALERT);
            });
        });
    });
}

void empty_items(const CallPtr& c) { empty(c, Emptied::Items); }
void empty_bots(const CallPtr& c) { empty(c, Emptied::Bots); }
void empty_pets(const CallPtr& c) { empty(c, Emptied::Pets); }

// :reload, as ReloadRoomCommand: once this is done, everyone in the room is put out of it, and sent back in (RoomForward).
void reload(const CallPtr& c) {
    c->taken();
    c->hotel.rooms.reload({.room_id = c->room_id});
}

// ---- from VIP ----

// :freezebots, as FreezeBotsCommand: the room's owner stops its bots walking, or lets them again.
void freeze_bots(const CallPtr& c) {
    c->taken();
    c->texts({"commands.succes.cmd_freeze_bots.unfrozen", "commands.succes.cmd_freeze_bots.frozen", "generic.cannot_do_that"},
                   [c](const Values& t) {
                       c->hotel.rooms.get_room({.room_id = c->room_id}, [c, t](const Result<rooms::Room>& room) {
                           if (!room) return;
                           const auto freeze = [c, t, walks = !room->allow_bots_walk] {
                               c->hotel.rooms.set_room({.room_id = c->room_id, .allow_bots_walk = walks});
                               c->whisper(t.get(walks ? "commands.succes.cmd_freeze_bots.unfrozen" : "commands.succes.cmd_freeze_bots.frozen"));
                           };
                           if (room->owner_id == c->user_id) return freeze();
                           const users::HasPermission any_room{.user_id = c->user_id, .permission = "acc_anyroomowner"};
                           c->hotel.users.has_permission(any_room, [c, t, freeze](const Result<users::Allowed>& any) {
                               if (any && any->allowed) return freeze();
                               c->whisper(t.get("generic.cannot_do_that"), BUBBLE_ALERT);
                           });
                       });
                   });
}

// :handitem <item>, as HandItemCommand: something in the user's hand.
void hand_item(const CallPtr& c) {
    c->taken();
    if (c->size() != 2) return;
    if (const std::optional<int32_t> item = java_int(c->word(1))) c->hotel.rooms.give_hand_item({.user_id = c->user_id, .item = *item});
}

// ---- the table ----


// Each command's keys, as the base data's texts have them (commands.keys.cmd_*), or as the command names them itself.
constexpr Keys<4> ABOUT_KEYS{"about", "info", "online", "server"};
constexpr Keys<2> ARCTURUS_KEYS{"arcturus", "emulator"};
constexpr Keys<1> PLUGINS_KEYS{"plugins"};
constexpr Keys<1> SIT_KEYS{"sit"};
constexpr Keys<1> STAND_KEYS{"stand"};
constexpr Keys<1> LAY_KEYS{"lay"};
constexpr Keys<2> HABNAM_KEYS{"habnam", "gangnam"};
constexpr Keys<4> MUTE_BOTS_KEYS{"mutebots", "ignorebots", "mute_bots", "ignore_bots"};
constexpr Keys<4> MUTE_PETS_KEYS{"mutepets", "ignorepets", "mute_pets", "ignore_pets"};
constexpr Keys<3> ALLOW_TRADING_KEYS{"tradelock", "blocktrading", "disabletrade"};
constexpr Keys<1> BOTS_KEYS{"bots"};
constexpr Keys<2> COMMANDS_KEYS{"commands", "cmds"};
constexpr Keys<4> COORDS_KEYS{"coords", "cordinates", "coordinates", "position"};
constexpr Keys<3> DIAGONAL_KEYS{"diagonal", "disablediagonal", "diagonally"};
constexpr Keys<2> EJECT_ALL_KEYS{"ejectall", "ejectfurni"};
constexpr Keys<1> EMPTY_KEYS{"empty"};
constexpr Keys<3> EMPTY_BOTS_KEYS{"emptybots", "empty_bots", "deletebots"};
constexpr Keys<3> EMPTY_PETS_KEYS{"emptypets", "empty_pets", "deletepets"};
constexpr Keys<2> ENABLE_KEYS{"enable", "effect"};
constexpr Keys<3> HIDE_WIRED_KEYS{"hidewired", "hidemywired", "wiredbegone"};
constexpr Keys<2> PICK_ALL_KEYS{"pickall", "pickupall"};
constexpr Keys<3> RELOAD_KEYS{"reload_room", "reload", "reloadroom"};
constexpr Keys<2> SET_SPEED_KEYS{"speed", "setspeed"};
constexpr Keys<4> FREEZE_BOTS_KEYS{"freeze_bot", "freezebot", "freezebots", "freeze_bots"};
constexpr Keys<3> HAND_ITEM_KEYS{"handitem", "item", "hand"};

// Who may, from the permissions table (rank 1 first): every rank; with rights in the room; from VIP; and :coords, members and
// Administrators.
constexpr std::string_view WITH_RIGHTS = "2222221", FROM_VIP = "0111111", COORDS_RANKS = "1000001";

constexpr Command ARCTURUS[] = {
    {"", EVERYONE, ABOUT_KEYS, about},
    {"cmd_allow_trading", EVERYONE, ALLOW_TRADING_KEYS, allow_trading},
    {"", EVERYONE, ARCTURUS_KEYS, arcturus},
    {"cmd_bots", EVERYONE, BOTS_KEYS, bots},
    {"cmd_commands", EVERYONE, COMMANDS_KEYS, list_commands},
    {"cmd_coords", COORDS_RANKS, COORDS_KEYS, coords},
    {"cmd_diagonal", EVERYONE, DIAGONAL_KEYS, diagonal},
    {"cmd_ejectall", EVERYONE, EJECT_ALL_KEYS, eject_all_items},
    {"cmd_empty_bots", EVERYONE, EMPTY_BOTS_KEYS, empty_bots},
    {"cmd_empty", EVERYONE, EMPTY_KEYS, empty_items},
    {"cmd_empty_pets", EVERYONE, EMPTY_PETS_KEYS, empty_pets},
    {"cmd_enable", EVERYONE, ENABLE_KEYS, enable},
    {"cmd_freeze_bots", FROM_VIP, FREEZE_BOTS_KEYS, freeze_bots},
    {"", EVERYONE, HABNAM_KEYS, habnam},
    {"cmd_hand_item", FROM_VIP, HAND_ITEM_KEYS, hand_item},
    {"cmd_hidewired", WITH_RIGHTS, HIDE_WIRED_KEYS, hide},
    {"", EVERYONE, LAY_KEYS, lay},
    {"", EVERYONE, MUTE_BOTS_KEYS, mute_bots},
    {"", EVERYONE, MUTE_PETS_KEYS, mute_pets},
    {"cmd_pickall", EVERYONE, PICK_ALL_KEYS, pick_all},
    {"", EVERYONE, PLUGINS_KEYS, plugins},
    {"cmd_reload_room", WITH_RIGHTS, RELOAD_KEYS, reload},
    {"cmd_setspeed", EVERYONE, SET_SPEED_KEYS, set_speed},
    {"", EVERYONE, SIT_KEYS, sit},
    {"", EVERYONE, STAND_KEYS, stand},
};

}  // namespace

void add_arcturus_commands(Commands& commands) {
    for (const Command& command : ARCTURUS) commands.add(command);
}

}  // namespace commands
