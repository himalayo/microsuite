// Arcturus Morningstar's chat commands (Arcturus-Community's habbohotel/commands), as rows of the command table: what each says
// and does, the texts it says it with (emulator_texts, read when the command runs), and who may use it (the base data's permissions
// table, a column per command).
//
// A handler decides at once whether the line was a command (Arcturus's handle returning true) or is said after all. What it then
// sends waits for the texts it needs, all at once, so it goes out in Arcturus's order; the state it changes changes then too.
#include <algorithm>
#include <array>
#include <charconv>
#include <cstdio>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "core/clock.hpp"
#include "hotel/bots/bot.hpp"
#include "hotel/bots/composers.hpp"
#include "hotel/commands/commands.hpp"
#include "hotel/common/settings.hpp"
#include "hotel/common/text.hpp"
#include "hotel/groups/membership.hpp"
#include "hotel/hotel.hpp"
#include "hotel/inventory/composers.hpp"
#include "hotel/items/interactions/interactions.hpp"
#include "hotel/moderation/moderation.hpp"
#include "hotel/pets/composers.hpp"
#include "hotel/rooms/composers.hpp"
#include "hotel/rooms/entry.hpp"
#include "hotel/rooms/expressions.hpp"
#include "hotel/rooms/furniture.hpp"
#include "hotel/rooms/hand_items.hpp"
#include "hotel/rooms/rights.hpp"
#include "hotel/rooms/walking.hpp"
#include "hotel/users/composers.hpp"
#include "hotel/users/furniture.hpp"
#include "hotel/wired/wired.hpp"
#include "platform/platform.hpp"

namespace hotel::commands {

namespace {

constexpr std::string_view NAME = "esp32-hotel";  // what :about calls the hotel (Arcturus's Emulator.version)
constexpr int32_t EFFECT_HABNAM = 140;
constexpr int64_t HABNAM_S = 30;
constexpr int32_t MANY_USERS = 10;  // :empty's warning is an alert in a room with more than this many users, a whisper otherwise

int64_t now_s() { return core::now_us() / core::US_PER_S; }

// ---- what handlers share ----

// Then, once the texts are read, with the user still in the room the command was said in: what the command does.
using Then = std::function<void(Hotel& h, User& u, Room& room, RoomUnit& unit, const Settings& texts)>;
void later(Call& call, std::vector<std::string> keys, Then then) {
    const int32_t room_id = call.room.id;
    with_texts(call.h, call.user, std::move(keys), [room_id, then = std::move(then)](Hotel& h, User& u, const Settings& texts) {
        Room* room = u.room;
        RoomUnit* unit = room && room->id == room_id ? room->unit_of(u) : nullptr;
        if (unit) then(h, u, *room, *unit, texts);
    });
}

// Java's Integer.parseInt: the whole word, an optional sign and digits, in range.
std::optional<int32_t> java_int(std::string_view s) {
    if (!s.empty() && s[0] == '+') s.remove_prefix(1);
    int32_t n = 0;
    const auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), n);
    if (s.empty() || ec != std::errc{} || end != s.data() + s.size()) return std::nullopt;
    return n;
}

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

// The user in the room with this name, any case (Arcturus's Room.getHabbo).
User* in_room_named(Room& room, std::string_view name) {
    for (RoomUnit& unit : room.users())
        if (text::iequals(unit.user->username(), name)) return unit.user;
    return nullptr;
}

// The online user with this name, any case (Arcturus's HabboManager.getHabbo).
User* online_named(Hotel& h, std::string_view name) {
    for (User& u : h.users)
        if (u.id > 0 && u.online() && text::iequals(u.username(), name)) return &u;
    return nullptr;
}

// ---- for everyone ----

// :about, as Arcturus's AboutCommand: the hotel and how it is doing, in an alert, and the credits in the client's messages window.
bool about(Call& c) {
    size_t online = 0, rooms = 0;
    for (const User& u : c.h.users) online += u.id > 0 && u.online();
    for (const Room& r : c.h.rooms.all()) rooms += r.active;
    const int64_t seconds = core::now_us() / core::US_PER_S;
    const int64_t day = seconds / 86400, hours = seconds / 3600 - day * 24, minute = seconds / 60 - seconds / 3600 * 60,
                  second = seconds - seconds / 60 * 60;
    const auto unit = [](int64_t n, const char* one, const char* many) { return std::to_string(n) + (n > 1 ? many : one); };
    std::string message = "<b>" + std::string(NAME) + "</b>\r\n";
    message += "<b>Hotel Statistics</b>\r- Online Users: " + std::to_string(online) + "\r- Active Rooms: " + std::to_string(rooms) +
               "\r\n<b>Server Statistics</b>\r- Uptime: " + unit(day, " day, ", " days, ") + unit(hours, " hour, ", " hours, ") +
               unit(minute, " minute, ", " minutes, ") + unit(second, " second!", " seconds!") + "\r\n";
    message += "\r<b>Answers Nitro as Arcturus Morningstar does.</b>";
    alert(c.user, std::move(message));
    send_to(c.user, MessagesForYouComposer{{std::string(NAME) + " answers Nitro as Arcturus Morningstar (Arcturus-Community) does."}});
    return true;
}

// :arcturus, as ArcturusCommand: what the hotel runs on.
bool arcturus(Call& c) {
    whisper(c.user, std::string(NAME) + " answers Nitro as Arcturus Morningstar does.", BUBBLE_ALERT);
    return true;
}

// :plugins, as PluginsCommand: the plugins loaded, in an alert (commands.plugins.oldstyle is off). The hotel's are compiled in.
bool plugins(Call& c) {
    alert(c.user, "Plugins (0)\r");
    return true;
}

// :sit and :stand, as SitCommand and StandCommand: not on a horse.
bool sit(Call& c) {
    if (!c.unit.riding_pet) make_sit(c.room, c.unit);
    return true;
}

bool stand(Call& c) {
    if (!c.unit.riding_pet) make_stand(c.room, c.unit);
    return true;
}

// :lay, as LayCommand: the user's status sent again where they are (Arcturus's updateHabbo), then, on a straight rotation, lying
// down when the three tiles in front are open; when they are not, the line is said.
bool lay(Call& c) {
    if (!can_force_posture(c.room, c.unit)) return true;
    const RoomItem* top = top_item_at(c.room, c.unit.x, c.unit.y);
    if (top && top->definition && !top->definition->allow_sit()) {  // updateRoomUnit: no sitting where nothing to sit on
        c.unit.sitting = false;
        c.unit.furni_sit.reset();
    }
    send_status(c.room, c.unit);
    c.unit.body_rotation -= c.unit.body_rotation % 2;
    for (int32_t i = 1; i <= 3; i++) {
        auto [x, y] = std::pair{c.unit.x, c.unit.y};
        for (int32_t step = 0; step < i; step++) std::tie(x, y) = tile_in_front(x, y, c.unit.body_rotation);
        if (!on_map(c.room, x, y) || tile_state(c.room, x, y) != TileState::Open) return false;
    }
    c.unit.laying = true;
    send_status(c.room, c.unit);
    return true;
}

// :habnam, as HabnamCommand: the club's dance, for 30 seconds; without the club, the line is said.
bool habnam(Call& c) {
    if (!c.user.inventory.club.active(now_s())) return false;
    give_effect(c.room, c.unit, EFFECT_HABNAM, HABNAM_S, now_s());
    return true;
}

// :mutebots and :mutepets, as MuteBotsCommand and MutePetsCommand: bots' (pets') chat not heard, or heard again.
bool mute_bots(Call& c) {
    later(c, {"commands.succes.cmd_mute_bots.ignored", "commands.succes.cmd_mute_bots.unignored"},
          [](Hotel&, User& u, Room&, RoomUnit&, const Settings& t) {
              u.settings.ignore_bots = !u.settings.ignore_bots;
              u.mark_saved();
              whisper(u, t.str(u.settings.ignore_bots ? "commands.succes.cmd_mute_bots.ignored" : "commands.succes.cmd_mute_bots.unignored", ""),
                      BUBBLE_ALERT);
          });
    return true;
}

bool mute_pets(Call& c) {
    later(c, {"commands.succes.cmd_mute_pets.ignored", "commands.succes.cmd_mute_pets.unignored"},
          [](Hotel&, User& u, Room&, RoomUnit&, const Settings& t) {
              u.settings.ignore_pets = !u.settings.ignore_pets;
              u.mark_saved();
              whisper(u, t.str(u.settings.ignore_pets ? "commands.succes.cmd_mute_pets.ignored" : "commands.succes.cmd_mute_pets.unignored", ""),
                      BUBBLE_ALERT);
          });
    return true;
}

// ---- for members ----

// :commands, as CommandsCommand: those the user's rank may use (with a permission), by their permission, in the messages window.
bool list_commands(Call& c) {
    std::vector<const Command*> mine;
    const size_t rank = size_t(c.user.rank().id) - 1;
    for (const Command* command : c.h.commands.all())
        if (!command->permission.empty() && rank < command->ranks.size() && command->ranks[rank] != '0') mine.push_back(command);
    std::ranges::stable_sort(mine, [](const Command* a, const Command* b) {
        return std::ranges::lexicographical_compare(a->permission, b->permission, {}, text::lower, text::lower);  // compareToIgnoreCase
    });
    std::vector<std::string> keys{"commands.generic.cmd_commands.text"};
    for (const Command* command : mine) keys.push_back("commands.description." + std::string(command->permission));
    later(c, keys, [mine, keys](Hotel&, User& u, Room&, RoomUnit&, const Settings& t) {
        std::string message = std::string(t.str(keys[0], "")) + "(" + std::to_string(mine.size()) + "):\r\n";
        for (size_t i = 1; i < keys.size(); i++) message += std::string(t.str(keys[i], keys[i])) + "\r";
        send_to(u, MessagesForYouComposer{{std::move(message)}});
    });
    return true;
}

constexpr std::string_view ROTATIONS[] = {"NORTH", "NORTH_EAST", "EAST", "SOUTH_EAST", "SOUTH", "SOUTH_WEST", "WEST", "NORTH_WEST"};
constexpr std::string_view TILE_STATES[] = {"OPEN", "BLOCKED", "SIT", "LAY", "INVALID"};

// :coords [x y], as CoordsCommand: where the user is, or about a tile, in an alert. A word that is no number: the line is said.
bool coords(Call& c) {
    const Room& room = c.room;
    if (!room.model_data) return false;
    if (c.size() == 1) {
        const RoomUnit& u = c.unit;
        const int32_t x = u.x, y = u.y;
        const bool sits = u.sitting || u.furni_sit.has_value();
        const std::string z = sits ? (u.furni_sit ? height_string(*u.furni_sit) : "0.5") : java_double(u.z);
        const TileState state = tile_state(room, x, y);
        const auto rotation = [](int32_t r) { return std::string(ROTATIONS[r & 7]) + "-" + std::to_string(r & 7); };
        const std::string relative = std::to_string(relative_height(room, x, y)), stack = java_double(tile_stack_height(room, x, y));
        const std::string head = rotation(u.head_rotation), body = rotation(u.body_rotation);
        later(c, {"commands.generic.cmd_coords.title", "generic.rotation.head", "generic.rotation.body", "generic.sitting", "generic.yes", "generic.no"},
              [=](Hotel&, User& user, Room&, RoomUnit&, const Settings& t) {
                  alert(user, std::string(t.str("commands.generic.cmd_coords.title", "")) + "\r\nx: " + std::to_string(x) + "\ry: " +
                                  std::to_string(y) + "\rz: " + z + "\r" + std::string(t.str("generic.rotation.head", "")) + ": " + head + "\r" +
                                  std::string(t.str("generic.rotation.body", "")) + ": " + body + "\r" + std::string(t.str("generic.sitting", "")) +
                                  ": " + std::string(t.str(sits ? "generic.yes" : "generic.no", "")) + "\rTile State: " +
                                  std::string(TILE_STATES[size_t(state)]) + "\rTile Walkable: " + (state == TileState::Open ? "true" : "false") +
                                  "\rTile relative height: " + relative + "\rTile stack height: " + stack);
              });
        return true;
    }
    const std::optional<int16_t> x = java_short(c.word(1)), y = java_short(c.word(2));
    if (!x || !y) return false;  // Short.valueOf throws
    if (!on_map(room, *x, *y)) {
        later(c, {"generic.tile.not.exists"}, [](Hotel&, User& u, Room&, RoomUnit&, const Settings& t) { whisper(u, t.str("generic.tile.not.exists", "")); });
        return true;
    }
    const TileState state = tile_state(room, *x, *y);
    const std::string message = "\r\nx: " + std::to_string(*x) + "\ry: " + std::to_string(*y) + "\rz: " +
                                std::to_string(room.model_data->tile_height(*x, *y)) + "\rTile State: " + std::string(TILE_STATES[size_t(state)]) +
                                "\rTile Relative Height: " + std::to_string(relative_height(room, *x, *y)) + "\rTile Stack Height: " +
                                java_double(tile_stack_height(room, *x, *y)) + "\rTile Walkable: " + (state == TileState::Open ? "Yes" : "No") + "\r";
    later(c, {"commands.generic.cmd_coords.title"}, [message](Hotel&, User& u, Room&, RoomUnit&, const Settings& t) {
        alert(u, std::string(t.str("commands.generic.cmd_coords.title", "")) + message);
    });
    return true;
}

// :diagonal, as DiagonalCommand: with rights, units no longer step diagonally, or do again; without, the line is said.
bool diagonal(Call& c) {
    if (!has_rights(c.room, c.user)) return false;
    later(c, {"commands.succes.cmd_diagonal.disabled", "commands.succes.cmd_diagonal.enabled"}, [](Hotel& h, User& u, Room& room, RoomUnit&, const Settings& t) {
        room.move_diagonally = !room.move_diagonally;
        h.rooms.changed(room);
        whisper(u, t.str(room.move_diagonally ? "commands.succes.cmd_diagonal.enabled" : "commands.succes.cmd_diagonal.disabled", ""), BUBBLE_ALERT);
    });
    return true;
}

// :enable <effect> [user], as EnableCommand: the effect on oneself, or on someone in the room with acc_enable_others; not on a horse,
// nor an effect the rank is below (special_enables). An effect that is no number: the line is said.
bool enable(Call& c) {
    if (c.size() < 2) return true;
    const std::optional<int32_t> effect = java_int(c.word(1));
    if (!effect) return false;
    User* target = c.size() == 3 ? in_room_named(c.room, c.word(2)) : &c.user;
    if (!target || (target != &c.user && c.user.rank().enable_others != Access::Yes)) return true;
    RoomUnit* unit = c.room.unit_of(*target);
    if (!unit || unit->riding_pet) return true;
    if (effect_blocked(*effect, target->rank().id)) {
        later(c, {"commands.error.cmd_enable.not_allowed"},
              [](Hotel&, User& u, Room&, RoomUnit&, const Settings& t) { whisper(u, t.str("commands.error.cmd_enable.not_allowed", ""), BUBBLE_ALERT); });
        return true;
    }
    give_effect(c.room, *unit, *effect, EFFECT_FOR_EVER, now_s());
    return true;
}

// :speed <speed>, as SetSpeedCommand: with rights, the room's roller speed, from -1 to hotel.rollers.speed.maximum; without, the line is
// said.
bool set_speed(Call& c) {
    if (!has_rights(c.room, c.user)) return false;
    const std::optional<int32_t> speed = java_int(c.word(1));
    const int32_t room_id = c.room.id;
    with_settings(c.h, c.user, {"hotel.rollers.speed.maximum"}, [speed, room_id](Hotel& h, User& user, const Settings& settings) {
        const int32_t max = settings.i32("hotel.rollers.speed.maximum", 0);
        with_texts(h, user, {"commands.error.cmd_setspeed.invalid_amount", "commands.error.cmd_setspeed.bounds", "commands.succes.cmd_setspeed"},
                   [speed, room_id, max](Hotel& h, User& u, const Settings& t) {
                       Room* room = u.room;
                       if (!room || room->id != room_id || !room->unit_of(u)) return;
                       if (!speed) return whisper(u, t.str("commands.error.cmd_setspeed.invalid_amount", ""), BUBBLE_ALERT);
                       if (*speed < -1 || *speed > max) return whisper(u, t.str("commands.error.cmd_setspeed.bounds", ""), BUBBLE_ALERT);
                       const int32_t old = room->roller_speed;
                       room->roller_speed = *speed;
                       h.rooms.changed(*room);
                       whisper(u,
                               replace(replace(std::string(t.str("commands.succes.cmd_setspeed", "")), "%oldspeed%", std::to_string(old)),
                                       "%newspeed%", std::to_string(*speed)),
                               BUBBLE_ALERT);
                   });
    });
    return true;
}

// :tradelock <user> <Yes|No>, as AllowTradingCommand: whether the user may trade. Anyone online is told (UserPerks); anyone else is
// changed all the same.
bool allow_trading(Call& c) {
    const std::string name(c.word(1)), option(c.word(2));
    const size_t n = c.size();
    later(c,
          {"commands.error.cmd_allow_trading.forgot_username", "commands.error.cmd_allow_trading.forgot_trade", "generic.yes", "generic.no",
           "commands.succes.cmd_allow_trading.enabled", "commands.succes.cmd_allow_trading.disabled", "commands.error.cmd_allow_trading.user_not_found",
           "commands.error.cmd_allow_trading.incorrect_setting"},
          [name, option, n](Hotel& h, User& u, Room&, RoomUnit&, const Settings& t) {
              const auto text = [&t, &name](const char* key) { return replace(std::string(t.str(key, "")), "%username%", name); };
              if (n == 1) return whisper(u, t.str("commands.error.cmd_allow_trading.forgot_username", ""));
              if (n == 2) return whisper(u, text("commands.error.cmd_allow_trading.forgot_trade"));
              const std::string_view yes = t.str("generic.yes", ""), no = t.str("generic.no", "");
              if (!text::iequals(option, yes) && !text::iequals(option, no)) {
                  std::string message = replace(text("commands.error.cmd_allow_trading.incorrect_setting"), "%enabled%", yes);
                  return whisper(u, replace(std::move(message), "%disabled%", no));
              }
              const bool enabled = text::iequals(option, yes);
              User* target = online_named(h, name);
              if (!target)
                  for (User& other : h.users)
                      if (other.id > 0 && text::iequals(other.username(), name)) target = &other;
              if (!target) return whisper(u, text("commands.error.cmd_allow_trading.user_not_found"));
              target->can_trade = enabled;
              target->mark_saved();
              whisper(u, text(enabled ? "commands.succes.cmd_allow_trading.enabled" : "commands.succes.cmd_allow_trading.disabled"));
              if (target->online()) send_to(*target, UserPerksComposer{*target});
          });
    return true;
}

// :hidewired, as HideWiredCommand: the room's owner hides its wired, or shows it again; anyone else is told they may not.
bool hide(Call& c) {
    later(c, {"commands.succes.cmd_hidewired.hidden", "commands.succes.cmd_hidewired.shown", "commands.errors.cmd_hidewired.permission"},
          [](Hotel& h, User& u, Room& room, RoomUnit&, const Settings& t) {
              if (!is_room_owner(room, u)) return whisper(u, t.str("commands.errors.cmd_hidewired.permission", ""));
              hide_wired(h, room, !room.hide_wired);
              h.rooms.changed(room);
              whisper(u, t.str(room.hide_wired ? "commands.succes.cmd_hidewired.hidden" : "commands.succes.cmd_hidewired.shown", ""));
          });
    return true;
}

// :bots, as BotsCommand: with rights, the room's bots in an alert; without, the line is said.
bool bots(Call& c) {
    if (!has_rights(c.room, c.user)) return false;
    later(c, {"total", "generic.bot.name", "generic.bot.id"}, [](Hotel& h, User& u, Room& room, RoomUnit&, const Settings& t) {
        const std::vector<Bot*> in_room = h.bots.in_room(room.id);
        std::string message = std::string(t.str("total", "")) + ": " + std::to_string(in_room.size());
        for (const Bot* b : in_room)
            message += "\r<b>" + std::string(t.str("generic.bot.name", "")) + "</b>: " + b->name + " <b>" + std::string(t.str("generic.bot.id", "")) +
                       "</b>: " + std::to_string(b->id);
        alert(u, std::move(message));
    });
    return true;
}

// Arcturus's ejectAll: every item (but stickies, and but the keeper's own) back to its owner, who is then shown them all as new.
void eject_items(Hotel& h, Room& room, const User* keeper) {
    std::vector<std::pair<int32_t, std::vector<int32_t>>> by_owner;
    for (const RoomItem& item : room.items) {
        if ((keeper && item.owner_id == keeper->id) || &item.interaction() == &items::interactions::postit()) continue;
        auto it = std::ranges::find(by_owner, item.owner_id, &std::pair<int32_t, std::vector<int32_t>>::first);
        if (it == by_owner.end()) it = by_owner.insert(by_owner.end(), {item.owner_id, {}});
        it->second.push_back(item.id);
    }
    for (const auto& [owner_id, ids] : by_owner) {
        for (const int32_t id : ids) pick_up(h, room, id);
        if (User* owner = h.users.find_by_id(owner_id); owner && owner->online())
            send_to(*owner, AddHabboItemComposer{AddHabboItemComposer::CATEGORY_FURNI, ids});
    }
}

// :pickall, as PickallCommand: the room's owner picks up everything in it; anyone else, their own furniture in it (which Arcturus
// shows them as new before it is picked up).
bool pick_all(Call& c) {
    if (is_room_owner(c.room, c.user)) {
        eject_items(c.h, c.room, nullptr);
        return true;
    }
    std::vector<int32_t> mine;
    for (const RoomItem& item : c.room.items)
        if (item.owner_id == c.user.id) mine.push_back(item.id);
    send_to(c.user, AddHabboItemComposer{AddHabboItemComposer::CATEGORY_FURNI, mine});
    for (const int32_t id : mine) pick_up(c.h, c.room, id);
    return true;
}

// :ejectall, as EjectAllCommand: the room's owner (or its group's admin) sends everyone else's furniture back to them.
bool eject_all_items(Call& c) {
    if (is_room_owner(c.room, c.user) || (c.room.group && group_rights_level(*c.room.group, c.user.id) >= RIGHTS_GROUP_ADMIN))
        eject_items(c.h, c.room, &c.user);
    return true;
}

// What :empty, :emptybots and :emptypets empty.
enum class Emptied { Items, Bots, Pets };

// EmptyInventoryCommand and its bots' and pets' kin: without "Yes" (exactly, as Arcturus compares it), a warning; with it, the user's
// own inventory (or, with acc_empty_others, the one named's) is emptied, and they are shown it empty.
bool empty(Call& c, Emptied what) {
    const char* name = what == Emptied::Items ? "cmd_empty" : what == Emptied::Bots ? "cmd_empty_bots" : "cmd_empty_pets";
    const std::string verify = std::string("commands.succes.") + name + ".verify", cleared = std::string("commands.succes.") + name + ".cleared",
                      error = std::string("commands.error.") + name;
    const std::string first(c.word(1)), other(c.word(2));
    const size_t n = c.size();
    const bool others = c.user.rank().empty_others == Access::Yes;
    later(c, {"generic.yes", verify, cleared, error}, [=](Hotel& h, User& u, Room& room, RoomUnit&, const Settings& t) {
        const std::string_view yes = t.str("generic.yes", "");
        const bool warn = what == Emptied::Items ? n == 1 || (n == 2 && first != yes) : n == 1 || (n >= 2 && first != yes);
        if (warn) {
            const std::string message = replace(std::string(t.str(verify, "")), "%generic.yes%", yes);
            if (int32_t(room.user_count()) > MANY_USERS) alert(u, message);
            else whisper(u, message, BUBBLE_ALERT);
            return;
        }
        if (n < 2 || !text::iequals(first, yes)) return;
        User* target = n == 3 && others ? online_named(h, other) : &u;
        if (!target) return whisper(u, t.str(error, ""), BUBBLE_ALERT);
        if (what == Emptied::Items) {
            std::vector<int32_t> ids;
            for (const inventory::Item& item : target->inventory.items.items()) ids.push_back(item.id);
            for (const int32_t id : ids) target->inventory.items.remove(id);
            target->mark_saved();
            send_to(*target, InventoryRefreshComposer{});
            // Arcturus sends the target the user's own furniture: empty, unless they emptied someone else's.
            if (u.inventory.items.size() == 0) send_to(*target, InventoryItemsComposer{1, -1, {}});
            else if (target == &u) send_inventory_items(h, u);
        } else if (what == Emptied::Bots) {
            for (const Bot* b : h.bots.inventory_of(target->id)) h.bots.remove(b->id);
            send_to(*target, InventoryRefreshComposer{});
            send_to(*target, BotInventoryComposer{h.bots.inventory_of(target->id)});
        } else {
            for (const Pet* p : h.pets.store.inventory_of(target->id)) h.pets.store.remove(p->id);
            send_to(*target, InventoryRefreshComposer{});
            send_to(*target, PetsInventoryComposer{{}});
        }
        whisper(u, replace(std::string(t.str(cleared, "")), "%username%", target->username()), BUBBLE_ALERT);
    });
    return true;
}

bool empty_items(Call& c) { return empty(c, Emptied::Items); }
bool empty_bots(Call& c) { return empty(c, Emptied::Bots); }
bool empty_pets(Call& c) { return empty(c, Emptied::Pets); }

// :reload, as ReloadRoomCommand: once this is done, everyone in the room is put out of it, and sent back in (RoomForward).
bool reload(Call& c) {
    const int32_t room_id = c.room.id;
    Hotel* h = &c.h;
    platform::post([h, room_id] {
        Room* room = h->rooms.find(room_id);
        if (!room) return;
        std::vector<UserRef> were;
        for (RoomUnit& unit : room->users()) were.push_back(UserRef{unit.user->id});
        eject_all(*h, *room);
        for (const UserRef& ref : were)
            if (User* u = h->users.find(ref)) send_to(*u, RoomIdComposer{packets::out::ROOM_FORWARD, room_id});
    });
    return true;
}

// ---- from VIP ----

// :freezebots, as FreezeBotsCommand: the room's owner stops its bots walking, or lets them again.
bool freeze_bots(Call& c) {
    const bool owner = c.user.id == c.room.owner_id || c.user.rank().any_room_owner == Access::Yes;
    later(c, {"commands.succes.cmd_freeze_bots.unfrozen", "commands.succes.cmd_freeze_bots.frozen", "generic.cannot_do_that"},
          [owner](Hotel&, User& u, Room& room, RoomUnit&, const Settings& t) {
              if (!owner) return whisper(u, t.str("generic.cannot_do_that", ""), BUBBLE_ALERT);
              room.allow_bots_walk = !room.allow_bots_walk;
              whisper(u, t.str(room.allow_bots_walk ? "commands.succes.cmd_freeze_bots.unfrozen" : "commands.succes.cmd_freeze_bots.frozen", ""));
          });
    return true;
}

// :handitem <item>, as HandItemCommand: something in the user's hand.
bool hand_item(Call& c) {
    if (c.size() != 2) return true;
    if (const std::optional<int32_t> item = java_int(c.word(1))) give_hand_item(c.room, c.unit, *item);
    return true;
}

// ---- the table ----

template <size_t N>
using Keys = std::array<std::string_view, N>;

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

void add_arcturus_commands(Hotel& h) {
    for (const Command& command : ARCTURUS) add_command(h, command);
}

}  // namespace hotel::commands
