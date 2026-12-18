#include "hotel/rooms/settings.hpp"

#include <algorithm>
#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

#include "core/redis.hpp"
#include "hotel/common/text.hpp"
#include "hotel/hotel.hpp"
#include "hotel/rooms/categories.hpp"
#include "hotel/protocol/codec.hpp"
#include "hotel/protocol/composer.hpp"
#include "hotel/protocol/packets.hpp"
#include "hotel/protocol/router.hpp"
#include "hotel/rooms/composers.hpp"
#include "hotel/rooms/entry.hpp"
#include "hotel/rooms/rooms.hpp"
#include "hotel/users/achievements.hpp"
#include "hotel/users/users.hpp"
#include "platform/platform.hpp"

namespace hotel {

namespace {

const char* TAG = "room_settings";

constexpr size_t MAX_NAME = 60;
constexpr size_t MAX_DESCRIPTION = 255;
constexpr int32_t MAX_TAGS = 2;
constexpr size_t MAX_TAG = 15;
constexpr size_t MAX_FILTER_WORD = 25, FILTER_WORD_CUT = 24;
constexpr std::string_view STAFF_TAGS[] = {"staff", "official", "habbo"};  // hotel.room.tags.staff
constexpr std::string_view FILTERED = "bobba";

// RoomEditSettingsErrorComposer's codes. (Arcturus adds a text, which Nitro's parser stops before.)
enum class SettingsError : int32_t {
    PasswordRequired = 5,
    NameMissing = 7,
    RestrictedTags = 12,
    TagsTooLong = 13,
};

class RoomSettingsDataComposer : public Composer {
public:
    explicit RoomSettingsDataComposer(const Room& r) : Composer(packets::out::ROOM_SETTINGS_DATA), r_(r) {}
protected:
    void body(Writer& w) const override {
        w.i32(r_.id).str(r_.name).str(r_.description).i32(int32_t(r_.state)).i32(r_.category).i32(r_.users_max).i32(r_.users_max);
        w.i32(int32_t(r_.tags.size()));
        for (const std::string& t : r_.tags) w.str(t);
        w.i32(r_.trade_mode).i32(r_.allow_pets).i32(r_.allow_pets_eat).i32(r_.allow_walkthrough).i32(r_.hide_wall);
        w.i32(r_.wall_thickness).i32(r_.floor_thickness);
        w.i32(r_.chat_mode).i32(r_.chat_weight).i32(r_.chat_speed).i32(r_.chat_distance).i32(r_.chat_protection);
        w.boolean(false);  // the navigator's dynamic categories: Arcturus's "IDK"
        w.i32(r_.mute_option).i32(r_.kick_option).i32(r_.ban_option);
    }
private:
    const Room& r_;
};

class RoomChatSettingsComposer : public Composer {
public:
    explicit RoomChatSettingsComposer(const Room& r) : Composer(packets::out::ROOM_CHAT_SETTINGS), r_(r) {}
protected:
    void body(Writer& w) const override {
        w.i32(r_.chat_mode).i32(r_.chat_weight).i32(r_.chat_speed).i32(r_.chat_distance).i32(r_.chat_protection);
    }
private:
    const Room& r_;
};

class RoomIdComposer : public Composer {
public:
    RoomIdComposer(uint16_t header, int32_t room_id) : Composer(header), id_(room_id) {}
protected:
    void body(Writer& w) const override { w.i32(id_); }
private:
    int32_t id_;
};

class RoomSettingsErrorComposer : public Composer {
public:
    RoomSettingsErrorComposer(int32_t room_id, SettingsError e) : Composer(packets::out::ROOM_SETTINGS_ERROR), id_(room_id), e_(e) {}
protected:
    void body(Writer& w) const override { w.i32(id_).i32(int32_t(e_)); }
private:
    int32_t id_;
    SettingsError e_;
};

class RoomFilterWordsComposer : public Composer {
public:
    explicit RoomFilterWordsComposer(const Room& r) : Composer(packets::out::ROOM_FILTER_WORDS), r_(r) {}
protected:
    void body(Writer& w) const override {
        w.i32(int32_t(r_.word_filter.size()));
        for (const std::string& word : r_.word_filter) w.str(word);
    }
private:
    const Room& r_;
};

// The settings as the owner sent them.
struct Saved {
    std::string name, description, password;
    int32_t state = 0, users_max = 0, category = 0;
    std::vector<std::string> tags;
    int32_t trade_mode = 0;
    bool allow_pets = false, allow_pets_eat = false, allow_walkthrough = false, hide_wall = false;
    int32_t wall_thickness = 0, floor_thickness = 0, mute_option = 0, kick_option = 0, ban_option = 0;
    int32_t chat_mode = 0, chat_weight = 0, chat_speed = 0, chat_distance = 0, chat_protection = 0;
};

void apply(Hotel& h, Room& room, User& owner, const Saved& s, bool category_allowed) {
    room.name = s.name;
    room.description = s.description;
    room.state = RoomState(s.state);
    if (!s.password.empty()) room.password = s.password;
    room.users_max = s.users_max;
    if (category_allowed) {
        room.category = s.category;
    } else {
        LOGW(TAG, "user %ld: category %ld does not exist or is above their rank", long(owner.id), long(s.category));
    }
    room.tags = s.tags;
    room.trade_mode = s.trade_mode;
    room.allow_pets = s.allow_pets;
    room.allow_pets_eat = s.allow_pets_eat;
    room.allow_walkthrough = s.allow_walkthrough;
    room.hide_wall = s.hide_wall;
    room.wall_thickness = s.wall_thickness;
    room.floor_thickness = s.floor_thickness;
    room.mute_option = s.mute_option;
    room.kick_option = s.kick_option;
    room.ban_option = s.ban_option;
    room.chat_mode = s.chat_mode;
    room.chat_weight = s.chat_weight;
    room.chat_speed = s.chat_speed;
    room.chat_distance = s.chat_distance;
    room.chat_protection = s.chat_protection;
    h.rooms.changed(room);
    send_room(room, RoomThicknessComposer{room});
    send_room(room, RoomChatSettingsComposer{room});
    send_room(room, RoomIdComposer{packets::out::ROOM_SETTINGS_UPDATED, room.id});
    send_to(owner, RoomIdComposer{packets::out::ROOM_SETTINGS_SAVED, room.id});
}

}  // namespace

bool may_vote(const Room& room, const User& user) { return room.owner_id != user.id && !user.voted_for(room.id); }

bool on_room_settings(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    if (!r.ok()) return false;
    if (const Room* room = h.rooms.find_active(id)) send(c, RoomSettingsDataComposer{*room});
    return true;
}

bool on_save_room_settings(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    if (!r.ok()) return false;
    Room* room = h.rooms.find_active(id);
    User& u = *c.user;
    if (!room || !is_room_owner(*room, u)) return true;
    Saved s;
    s.name = r.str();
    if (!r.ok()) return false;
    if (text::trim(s.name).empty() || text::chars(s.name) > MAX_NAME)
        return send(c, RoomSettingsErrorComposer{room->id, SettingsError::NameMissing}), true;
    s.description = r.str();
    if (!r.ok()) return false;
    if (text::chars(s.description) > MAX_DESCRIPTION) return true;
    const int32_t state = r.i32();
    if (!r.ok()) return false;
    if (state < 0) return true;  // Arcturus's RoomState.values()[state % 4] throws
    s.state = state % 4;
    s.password = r.str();
    if (!r.ok()) return false;
    if (RoomState(s.state) == RoomState::Password && s.password.empty() && room->password.empty())
        return send(c, RoomSettingsErrorComposer{room->id, SettingsError::PasswordRequired}), true;
    s.users_max = r.i32();
    s.category = r.i32();
    const int32_t count = std::min(r.i32(), MAX_TAGS);
    if (!r.ok()) return false;
    std::string joined;  // as Arcturus checks the staff's tags: in "tag;tag;"
    for (int32_t i = 0; i < count; i++) {
        const std::string_view tag = r.str();
        if (!r.ok()) return false;
        if (text::chars(tag) > MAX_TAG) return send(c, RoomSettingsErrorComposer{room->id, SettingsError::TagsTooLong}), true;
        if (std::ranges::find(s.tags, tag) == s.tags.end()) {
            s.tags.emplace_back(tag);
            joined += std::string(tag) + ";";
        }
    }
    for (const std::string_view staff : STAFF_TAGS)
        if (joined.find(staff) != std::string::npos)
            return send(c, RoomSettingsErrorComposer{room->id, SettingsError::RestrictedTags}), true;
    s.trade_mode = r.i32();
    s.allow_pets = r.boolean();
    s.allow_pets_eat = r.boolean();
    s.allow_walkthrough = r.boolean();
    s.hide_wall = r.boolean();
    s.wall_thickness = r.i32();
    s.floor_thickness = r.i32();
    s.mute_option = r.i32();
    s.kick_option = r.i32();
    s.ban_option = r.i32();
    s.chat_mode = r.i32();
    s.chat_weight = r.i32();
    s.chat_speed = r.i32();
    s.chat_distance = r.i32();
    s.chat_protection = r.i32();
    if (!r.ok()) return false;
    s.chat_distance = s.chat_distance == INT32_MIN ? INT32_MIN : std::abs(s.chat_distance);  // Java's Math.abs
    // The category, if it exists and the owner's rank may use it (RoomManager.hasCategory).
    const bool queued = query_for(h, u, {{"HGET", "navigator:flatcats", std::to_string(s.category)}},
                                  [s, room_id = room->id](Hotel& h, User& u, core::redis::Result& res) {
                                      Room* room = h.rooms.find_active(room_id);
                                      if (!room || !is_room_owner(*room, u)) return;
                                      RoomCategory category;
                                      const bool allowed = res.ok && res.replies[0].is_bulk() &&
                                                           parse_room_category(std::to_string(s.category), res.replies[0].str, category) &&
                                                           category.min_rank <= u.rank().id;
                                      apply(h, *room, u, s, allowed);
                                  });
    if (!queued) LOGW(TAG, "Redis queue full: room %ld's settings not saved", long(room->id));
    return true;
}

bool on_room_filter_words(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    if (!r.ok()) return false;
    const Room* room = h.rooms.find_active(id);
    if (!room || !has_rights(*room, *c.user)) return true;
    send(c, RoomFilterWordsComposer{*room});
    progress_achievement_named(h, *c.user, "SelfModRoomFilterSeen", 1);
    return true;
}

bool on_modify_room_filter(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    const bool add = r.boolean();
    std::string word(r.str());
    if (!r.ok()) return false;
    if (text::chars(word) > MAX_FILTER_WORD) word = std::string(text::cut_chars(word, FILTER_WORD_CUT));
    Room* room = c.user->room;
    if (!room || room->id != id || !is_room_owner(*room, *c.user)) return true;
    std::vector<std::string>& words = room->word_filter;
    // Found ignoring case, as the filter matches: "Bad" and "bad" are one word. Arcturus keeps both, and has no limit.
    const auto it = std::ranges::find_if(words, [&word](const std::string& w) { return text::iequals(w, word); });
    if (add && it == words.end() && !word.empty() && words.size() < Room::MAX_FILTER_WORDS) {
        words.push_back(std::move(word));
        h.rooms.changed(*room);
    } else if (!add && it != words.end()) {
        words.erase(it);
        h.rooms.changed(*room);
    }
    return true;
}

bool on_room_vote(Hotel& h, Connection& c, Reader& r) {
    r.i32();  // the vote: Arcturus counts any as a like
    if (!r.ok()) return false;
    User& u = *c.user;
    Room* room = u.room;
    if (!room || !may_vote(*room, u)) return true;
    room->score++;
    u.voted_rooms.push_back(room->id);
    u.mark_saved();
    h.rooms.changed(*room);
    for (RoomUnit& unit : room->users()) send_to(*unit.user, RoomScoreComposer{room->score, may_vote(*room, *unit.user)});
    return true;
}

void filter_room_chat(const Room& room, const User& speaker, std::string& message) {
    if (room.word_filter.empty() || speaker.rank().chat_no_filter == Access::Yes) return;
    // One pass over what was said, left to right: where words match, the longest becomes FILTERED, and what was put in is never looked
    // at again. Arcturus runs a replaceAll per word over the line the words before made: a filter of one-letter words ("b", "B",
    // "o", ...) made each pass up to five times longer, until a line was too big for memory, and the hotel went down with it. This
    // way a line grows at most to len(FILTERED) times its length.
    std::string out;
    size_t at = 0;
    while (at < message.size()) {
        size_t matched = 0;
        for (const std::string& word : room.word_filter)
            if (word.size() > matched && message.size() - at >= word.size() &&
                text::iequals(std::string_view(message).substr(at, word.size()), word))
                matched = word.size();
        if (matched) {
            out += FILTERED;
            at += matched;
        } else {
            out += message[at++];
        }
    }
    message = std::move(out);
}

void route_room_settings(Router& router) {
    namespace in = packets::in;
    router.add(in::GET_ROOM_SETTINGS, on_room_settings);
    router.add(in::SAVE_ROOM_SETTINGS, on_save_room_settings);
    router.add(in::GET_ROOM_FILTER_WORDS, on_room_filter_words);
    router.add(in::MODIFY_ROOM_FILTER_WORDS, on_modify_room_filter);
    router.add(in::ROOM_LIKE, on_room_vote);
}

}  // namespace hotel
