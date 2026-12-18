#include "hotel/bots/bots.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstdint>
#include <system_error>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/clock.hpp"
#include "hotel/bots/composers.hpp"
#include "hotel/common/random.hpp"
#include "hotel/common/text.hpp"
#include "hotel/events.hpp"
#include "hotel/hotel.hpp"
#include "hotel/protocol/codec.hpp"
#include "hotel/protocol/packets.hpp"
#include "hotel/protocol/router.hpp"
#include "hotel/rooms/composers.hpp"
#include "hotel/rooms/entry.hpp"
#include "hotel/rooms/expressions.hpp"
#include "hotel/rooms/furniture.hpp"
#include "hotel/rooms/pathfinding.hpp"
#include "hotel/rooms/walking.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

namespace {

// Arcturus's hotel.bot.placement.messages: one of them is said as a bot is placed.
constexpr std::string_view PLACEMENT_MESSAGES[] = {"Yo!", "Hello I'm a real party animal!", "Hello!"};
constexpr int32_t WALK_RADIUS = 5;      // hotel.bot.limit.walking.distance.radius
constexpr size_t MOTTO_MAX = 38;        // motto.max_length
constexpr size_t CHAT_DATA_MAX = 5112;  // the chat_lines column
constexpr int32_t ACTION_WAVE = 1;      // RoomUserAction.WAVE
constexpr int32_t ROTATION_SOUTH = 4;

int64_t now_s() { return core::now_us() / core::US_PER_S; }

std::string_view owner_name(Hotel& h, const Bot& b) {
    const User* owner = h.users.find_by_id(b.owner_id);
    return owner ? std::string_view{owner->username()} : std::string_view{};
}

bool may_manage(const Room& room, const User& u) { return room.owner_id == u.id || u.rank().any_room_owner == Access::Yes; }

RoomUnit* bot_unit(Room& room, int32_t bot_id) {
    for (RoomUnit& unit : room.units)
        if (unit.bot_id == bot_id && bot_id != 0) return &unit;
    return nullptr;
}

// The bot in the user's room by the id the client sends (its unit's negated id, or the bot's).
struct BotInRoom {
    Room* room = nullptr;
    Bot* bot = nullptr;
    RoomUnit* unit = nullptr;
};
BotInRoom bot_in_room(Hotel& h, Connection& c, int32_t id) {
    const auto [room, me] = in_room(c);
    if (!me) return {};
    if (id == INT32_MIN) return {room, nullptr, nullptr};  // no bot's, and not negated: -INT32_MIN is past an int32
    id = id < 0 ? -id : id;
    RoomUnit* unit = bot_unit(*room, id);
    Bot* bot = unit ? h.bots.find(id) : nullptr;
    if (!bot) return {room, nullptr, nullptr};
    return {room, bot, unit};
}

void send_bot(Hotel& h, Room& room, const Bot& b, const RoomUnit& unit) {
    const ShownBot shown[] = {{b, unit, owner_name(h, b)}};
    send_room(room, RoomBotsComposer{shown});
}

// Arcturus's Bot.talk: to everyone in the room who does not ignore bots (Room.botChat), in the bot's bubble; a wave with "o/", to
// everyone.
void talk(Room& room, const RoomUnit& unit, const Bot& b, std::string_view message) {
    const RoomChatComposer chat{packets::out::ROOM_USER_TALK, unit.id, message, 0, b.bubble};
    SharedPacket line{chat};
    for (RoomUnit& other : room.users())
        if (Connection* c = connection_of(*other.user); c && !other.user->settings.ignore_bots) line.send(*c);
    if (message == "o/" || message == "_o/") send_room(room, RoomUnitValueComposer{packets::out::ROOM_USER_ACTION, unit.id, ACTION_WAVE});
}

void replace_all(std::string& s, std::string_view what, std::string_view with) {
    for (size_t at = s.find(what); at != std::string::npos; at = s.find(what, at + with.size())) s.replace(at, what.size(), with);
}

std::vector<std::string_view> split(std::string_view s, std::string_view by) {
    std::vector<std::string_view> out;
    for (size_t at; (at = s.find(by)) != std::string_view::npos; s.remove_prefix(at + by.size())) out.push_back(s.substr(0, at));
    out.push_back(s);
    return out;
}

// Java's String.split: trailing empty parts dropped (all of them for a string of separators only, but one empty part for "").
std::vector<std::string_view> java_split(std::string_view s, std::string_view by) {
    std::vector<std::string_view> out = split(s, by);
    if (s.empty()) return out;
    while (!out.empty() && out.back().empty()) out.pop_back();
    return out;
}

// What Jsoup.parse(s).text() makes of a line: no tags, the common entities read, white space run together and trimmed.
std::string html_text(std::string_view s) {
    std::string out;
    bool space = false;
    const auto put = [&](char ch) {
        if (std::isspace(static_cast<unsigned char>(ch))) {
            space = !out.empty();
            return;
        }
        if (space) out += ' ';
        space = false;
        out += ch;
    };
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '<' && i + 1 < s.size() && (std::isalpha(static_cast<unsigned char>(s[i + 1])) || s[i + 1] == '/' || s[i + 1] == '!')) {
            const size_t end = s.find('>', i);
            if (end == std::string_view::npos) break;  // an open tag to the end: nothing more is text
            i = end;
            continue;
        }
        if (s[i] == '&') {
            static constexpr std::pair<std::string_view, char> ENTITIES[] = {
                {"&amp;", '&'}, {"&lt;", '<'}, {"&gt;", '>'}, {"&quot;", '"'}, {"&apos;", '\''}, {"&nbsp;", ' '}};
            bool read = false;
            for (const auto& [name, ch] : ENTITIES)
                if (s.substr(i, name.size()) == name) {
                    put(ch);
                    i += name.size() - 1;
                    read = true;
                    break;
                }
            if (read) continue;
        }
        put(s[i]);
    }
    return out;
}

// ---- in rooms ----

RoomUnit& add_bot_unit(Room& room, const Bot& b) {
    RoomUnit unit;
    unit.id = room.next_unit_id++;
    unit.bot_id = b.id;
    unit.x = unit.prev_x = unit.goal_x = b.x;
    unit.y = unit.prev_y = unit.goal_y = b.y;
    unit.z = unit.prev_z = b.z;
    unit.head_rotation = unit.body_rotation = b.rotation;
    unit.dance = b.dance;
    room.units.push_back(unit);
    return room.units.back();
}

// Arcturus's loadBots: each where it was placed, wearing its effect, its chat timer from now.
void load_bots(Hotel& h, const RoomStarted& e) {
    const int64_t now = now_s();
    for (Bot* b : h.bots.in_room(e.room.id)) {
        b->life = {.chat_after_s = now + b->chat_delay};
        RoomUnit& unit = add_bot_unit(e.room, *b);
        if (b->effect > 0) {
            unit.effect = b->effect;
            unit.effect_until_s = EFFECT_FOR_EVER;
        }
    }
}

// Who comes in is shown the bots (none, as Arcturus, is a list too), with each one's dance and status. A bot the room loaded off its
// model (a model changed since) stands at the door.
void show_bots(Hotel& h, const UsersShown& e) {
    Room& room = e.room;
    std::vector<ShownBot> shown;
    for (RoomUnit& unit : room.units) {
        const Bot* b = unit.bot_id ? h.bots.find(unit.bot_id) : nullptr;
        if (!b) continue;
        if (room.model_data && !is_tile(*room.model_data, unit.x, unit.y)) {
            const RoomModel& m = *room.model_data;
            unit.x = unit.prev_x = unit.goal_x = m.door_x();
            unit.y = unit.prev_y = unit.goal_y = m.door_y();
            unit.z = unit.prev_z = height_at(m, unit.x, unit.y);
            unit.head_rotation = unit.body_rotation = m.door_direction();
        }
        shown.push_back({*b, unit, owner_name(h, *b)});
    }
    send_to(e.user, RoomBotsComposer{shown});
    for (const ShownBot& s : shown) {
        if (s.unit.dance > 0) send_to(e.user, RoomUnitValueComposer{packets::out::ROOM_USER_DANCE, s.unit.id, s.unit.dance});
        send_to(e.user, RoomUserStatusComposer{std::span<const RoomUnit>{&s.unit, 1}});
    }
}

// Arcturus's getRandomWalkableTilesAround: any tile within the radius that is neither blocked nor off the model, or where it is.
void walk_near(Room& room, RoomUnit& unit) {
    const RoomModel& m = *room.model_data;
    std::vector<std::pair<int32_t, int32_t>> tiles;
    for (int32_t x = std::max<int32_t>(0, unit.x - WALK_RADIUS); x <= std::min<int32_t>(m.width() - 1, unit.x + WALK_RADIUS); x++)
        for (int32_t y = std::max<int32_t>(0, unit.y - WALK_RADIUS); y <= std::min<int32_t>(m.height() - 1, unit.y + WALK_RADIUS); y++)
            if (const TileState s = tile_state(room, x, y); s != TileState::Blocked && s != TileState::Invalid) tiles.emplace_back(x, y);
    if (tiles.empty()) return walk_to(room, unit, unit.x, unit.y);
    const auto [x, y] = tiles[size_t(random_below(int32_t(tiles.size())))];
    walk_to(room, unit, x, y);
}

// Arcturus's Bot.cycle: let roam, it walks somewhere near once its time out has passed; with lines to say of itself, it says the next
// when its delay is up, with the room's variables filled in.
void cycle_bot(Room& room, RoomUnit& unit, Bot& b, int64_t now, bool walk = true) {
    if (walk && b.walks && unit.x == unit.goal_x && unit.y == unit.goal_y && b.life.walk_after_s < now) {
        walk_near(room, unit);
        const int32_t time_out = random_below(20) * 2;
        b.life.walk_after_s = (time_out < 10 ? 5 : time_out) + now;
    }
    if (b.chat_lines.empty() || b.life.chat_after_s > now || !b.chat_auto) return;
    if (b.life.next_line >= b.chat_lines.size()) b.life.next_line = 0;
    std::string message = b.chat_lines[b.life.next_line];
    replace_all(message, "%owner%", room.owner_name);
    replace_all(message, "%item_count%", std::to_string(room.items.size()));
    replace_all(message, "%name%", b.name);
    replace_all(message, "%roomname%", room.name);
    replace_all(message, "%user_count%", std::to_string(room.user_count()));
    talk(room, unit, b, message);
    if (b.chat_random) b.life.next_line = size_t(random_below(int32_t(b.chat_lines.size())));
    else if (++b.life.next_line >= b.chat_lines.size()) b.life.next_line = 0;
    b.life.chat_after_s = now + b.chat_delay;
}

void cycle_bots(Hotel& h, const UnitsStepped& e) {
    const int64_t now = now_s();
    for (size_t i = 0; i < e.room.units.size(); i++) {
        RoomUnit& unit = e.room.units[i];
        if (unit.bot_id == 0) continue;
        if (Bot* b = h.bots.find(unit.bot_id)) cycle_bot(e.room, unit, *b, now, e.room.allow_bots_walk);  // frozen by :freezebots
    }
}

// Arcturus's dispose saves each bot as it is, but not where it stands: it is where it was placed when the room is loaded again.
void put_bots_away(Hotel& h, const RoomDisposed& e) {
    for (const RoomUnit& unit : e.room.units)
        if (Bot* b = unit.bot_id ? h.bots.find(unit.bot_id) : nullptr) b->life = {};
}

// Back to their owners: a removed room's bots (Arcturus's RequestDeleteRoomEvent).
void room_removed(Hotel& h, const RoomChanged& e) {
    if (h.rooms.find(e.room_id)) return;
    for (Bot* b : h.bots.in_room(e.room_id)) {
        b->room_id = 0;
        b->life = {};
        h.bots.changed(*b);
        if (User* owner = h.users.find_by_id(b->owner_id); owner && owner->online()) send_to(*owner, BotAddedComposer{*b});
    }
}

// ---- skills ----

// Skill 2: "lines;#;auto;#;delay;#;random", the lines split on "\r" (BotSaveSettingsEvent). False when a line is still changed
// after Jsoup's sixth go, when Arcturus clears the chat and saves nothing else.
bool save_chat(Bot& b, std::string_view data_string) {
    const std::vector<std::string_view> data = java_split(data_string, ";#;");
    std::vector<std::string> chat;
    size_t total = 0;
    for (size_t i = 0; i + 3 < data.size() && total <= BOT_CHAT_LENGTH_MAX; i++) {
        for (std::string_view part : java_split(data[i], "\r")) {
            std::string s{part};
            std::string filtered = html_text(s);
            for (int count = 0; !text::iequals(filtered, s); count++) {
                if (count >= 5) {
                    b.chat_lines.clear();
                    return false;
                }
                s = filtered;
                filtered = html_text(s);
            }
            if (s.empty()) continue;
            std::string line{text::cut_chars(s, BOT_CHAT_LENGTH_MAX - total)};
            total += text::chars(line);
            chat.push_back(std::move(line));
        }
    }
    if (data.size() < 3) return true;  // Arcturus reads past the end, and gives up
    int32_t speed = 7;  // Integer.parseInt, or 7 for what is not a number
    std::string_view d = data[data.size() - 2];
    if (d.size() > 1 && d[0] == '+' && d[1] != '-') d.remove_prefix(1);
    if (int32_t n = 0; std::from_chars(d.data(), d.data() + d.size(), n) == std::from_chars_result{d.data() + d.size(), std::errc{}})
        speed = std::max(n, BOT_CHAT_DELAY_MIN);
    const auto java_bool = [](std::string_view s) { return text::iequals(s, "true"); };
    b.chat_auto = java_bool(data[data.size() - 3]);
    b.chat_random = java_bool(data.back());
    // setChatDelay((short) delay): kept to a short, then between the least and most delays.
    b.chat_delay = std::clamp<int32_t>(int16_t(speed), BOT_CHAT_DELAY_MIN, BOT_CHAT_DELAY_MAX);
    b.life.chat_after_s = now_s() + b.chat_delay;
    b.chat_lines = std::move(chat);
    return true;
}

}  // namespace

bool on_bot_inventory(Hotel& h, Connection& c, Reader&) {
    const std::vector<Bot*> bots = h.bots.inventory_of(c.user->id);
    send(c, BotInventoryComposer{bots});
    return true;
}

// Arcturus's BotManager.placeBot.
bool on_place_bot(Hotel& h, Connection& c, Reader& r) {
    const int32_t bot_id = r.i32();
    const int32_t x = r.i32(), y = r.i32();
    if (!r.ok()) return false;
    const auto [room, me] = in_room(c);
    if (!me || !room->model_data) return true;
    User& u = *c.user;
    Bot* b = h.bots.find(bot_id);
    if (!b || b->owner_id != u.id || b->room_id != 0) return true;
    if (room->owner_id != u.id && u.rank().any_room_owner != Access::Yes && u.rank().place_furni != Access::Yes)
        return bubble(u, furni_error::NO_RIGHTS), true;
    const auto bots = std::ranges::count_if(room->units, [](const RoomUnit& x) { return x.bot_id != 0; });
    if (bots >= MAX_BOTS_IN_ROOM && u.rank().unlimited_bots != Access::Yes) return send(c, BotErrorComposer{BotError::MaxBots}), true;
    if (!is_tile(*room->model_data, x, y)) return true;
    const TileState state = tile_state(*room, x, y);
    const auto at = [x, y](const RoomUnit& unit) { return unit.x == x && unit.y == y; };
    if (std::ranges::any_of(room->users(), at) ||
        (state != TileState::Open && state != TileState::Sit && state != TileState::Lay))
        return true;
    if (std::ranges::any_of(room->units, [&at](const RoomUnit& unit) { return unit.bot_id != 0 && at(unit); }))
        return send(c, BotErrorComposer{BotError::TileNotFree}), true;
    // Arcturus's getTopHeightAt: the top item's top (a seat's less one), or the floor.
    const RoomItem* top = top_item_at(*room, x, y);
    b->room_id = room->id;
    b->x = x;
    b->y = y;
    b->z = top ? top->z + item_height(*top) - (top->definition->allow_sit() ? 1 : 0) : double(height_at(*room->model_data, x, y));
    b->rotation = ROTATION_SOUTH;
    b->dance = 0;  // a new unit, not dancing
    b->life = {.chat_after_s = b->life.chat_after_s};
    h.bots.changed(*b);
    RoomUnit& unit = add_bot_unit(*room, *b);
    send_bot(h, *room, *b, unit);
    send_room(*room, RoomUserStatusComposer{std::span<const RoomUnit>{&unit, 1}});
    status_sent(unit);
    send(c, BotRemovedComposer{b->id});
    // Bot.onPlace: its effect, and a greeting.
    give_effect(*room, unit, b->effect, EFFECT_FOR_EVER, now_s());
    talk(*room, unit, *b, PLACEMENT_MESSAGES[random_below(int32_t(std::size(PLACEMENT_MESSAGES)))]);
    cycle_bot(*room, unit, *b, now_s(), false);  // its first line, if its time has come
    return true;
}

// Arcturus's BotManager.pickUpBot.
bool on_pickup_bot(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    if (!r.ok()) return false;
    const auto [room, b, unit] = bot_in_room(h, c, id);
    if (!b) return true;
    User& u = *c.user;
    if (b->owner_id != u.id && u.rank().any_room_owner != Access::Yes) return true;
    if (u.rank().unlimited_bots != Access::Yes && h.bots.inventory_size(u.id) >= MAX_BOTS_IN_INVENTORY) {
        alert(u, "You can't buy or pickup anymore bots until you place some, the maximum amount of bots you are allowed is " +
                     std::to_string(MAX_BOTS_IN_INVENTORY) + ".");
        return true;
    }
    const int32_t unit_id = unit->id;
    std::erase_if(room->units, [b](const RoomUnit& x) { return x.bot_id == b->id; });
    send_room(*room, RoomUserRemoveComposer{unit_id});
    b->room_id = 0;
    b->owner_id = u.id;
    b->life = {.chat_after_s = b->life.chat_after_s};  // the same bot, its chat timer going on
    h.bots.changed(*b);
    send(c, BotAddedComposer{*b});
    return true;
}

bool on_bot_settings(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    const int32_t skill = r.i32();
    if (!r.ok()) return false;
    const auto [room, b, unit] = bot_in_room(h, c, id);
    if (!room || !may_manage(*room, *c.user) || !b) return true;
    send(c, BotSettingsComposer{*b, skill});
    return true;
}

// Arcturus's BotSaveSettingsEvent.
bool on_save_bot_settings(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    const int32_t skill = r.i32();
    if (!r.ok()) return false;
    const auto [room, b, unit] = bot_in_room(h, c, id);
    User& u = *c.user;
    if (!room || !may_manage(*room, u) || !b) return true;
    switch (skill) {
        case 1: {  // its owner's look
            b->figure = u.look();
            b->gender = u.gender();
            send_bot(h, *room, *b, *unit);
            send_bot(h, *room, *b, *unit);  // setFigure and setGender each show it
            const RoomUnit* mine = room->unit_of(u);
            b->effect = mine ? mine->effect : 0;
            give_effect(*room, *unit, b->effect, EFFECT_FOR_EVER, now_s());
            break;
        }
        case 2: {
            const std::string data{r.str()};
            if (!r.ok()) return false;
            if (text::chars(data) > CHAT_DATA_MAX) return true;
            if (!save_chat(*b, data)) {
                h.bots.changed(*b);
                return true;
            }
            break;
        }
        case 3: b->walks = !b->walks; break;
        case 4:
            b->dance = unit->dance = (unit->dance + 1) % 6;  // DanceType's six, NONE to DUCK_FUNK
            send_room(*room, RoomUnitValueComposer{packets::out::ROOM_USER_DANCE, unit->id, unit->dance});
            break;
        case 5: {
            const std::string name{r.str()};
            if (!r.ok()) return false;
            if (text::chars(name) > BOT_NAME_MAX || name.find_first_of("<>") != std::string::npos)
                return send(c, BotErrorComposer{BotError::NameNotAccepted}), true;
            b->name = name;
            send_room(*room, RoomUserNameChangedComposer{unit->id, unit->id, name});
            break;
        }
        case 9: {
            const std::string motto{r.str()};
            if (!r.ok()) return false;
            if (text::chars(motto) > MOTTO_MAX) return true;
            b->motto = motto;
            send_bot(h, *room, *b, *unit);
            break;
        }
        default: return true;
    }
    h.bots.changed(*b);
    return true;
}

namespace {

// Arcturus's BotsComponent loads one's bots at login, each with its chat timer from then.
void start_inventory(Hotel& h, const UserLoggedIn& e) {
    const int64_t now = now_s();
    for (Bot* b : h.bots.inventory_of(e.user.id)) b->life = {.chat_after_s = now + b->chat_delay};
}

}  // namespace

void listen_bots(Hotel& h) {
    h.events.listen<UserLoggedIn>(start_inventory);
    h.rooms.events.listen<RoomStarted>(load_bots);
    h.rooms.events.listen<UsersShown>(show_bots);
    h.rooms.events.listen<UnitsStepped>(cycle_bots);
    h.rooms.events.listen<RoomDisposed>(put_bots_away);
    h.events.listen<RoomChanged>(room_removed);
}

void route_bots(Router& router) {
    namespace in = packets::in;
    router.add(in::BOT_INVENTORY, on_bot_inventory);
    router.add(in::BOT_PLACE, on_place_bot);
    router.add(in::BOT_PICKUP, on_pickup_bot);
    router.add(in::BOT_SETTINGS, on_bot_settings);
    router.add(in::BOT_SAVE_SETTINGS, on_save_bot_settings);
}

}  // namespace hotel
