// The user's own part of their saved record (hotel/persist): their profile, wallet, rank and achievements, client settings, the
// tour, and the users they ignore.
#include "hotel/users/record.hpp"

#include <algorithm>
#include <string>

#include "hotel/hotel.hpp"
#include "hotel/persist/record.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

namespace {

using namespace record;

void save(Hotel&, const UserSaving& e) {
    const User& u = e.user;
    cJSON* o = e.record;
    add(o, "look", u.look());
    add(o, "motto", u.motto());
    add(o, "gender", u.gender());
    add(o, "home_room", u.home_room());
    add(o, "credits", u.credits());
    add(o, "pixels", u.pixels());
    add(o, "points", u.points());
    add(o, "respect_received", u.respect_points_received());
    add(o, "respect_given", u.respect_points_given());
    add(o, "respect_to_give", u.respect_points_to_give());
    add(o, "pet_respect_to_give", u.pet_respect_points_to_give());
    add_bool(o, "allow_name_change", u.allow_name_change());
    add(o, "rank", u.rank().id);
    add(o, "achievement_score", u.achievement_score());
    add_pairs(o, "achievements", u.achievements(), &User::AchievementProgress::achievement_id, &User::AchievementProgress::progress);
    add_pairs(o, "currencies", u.currencies(), &Currency::type, &Currency::amount);
    add_bool(o, "nux", u.nux);
    add_time(o, "created", u.created_s);
    add_time(o, "last_online", u.last_online_s);
    cJSON* st = cJSON_CreateObject();
    add(st, "volume_system", u.settings.volume_system);
    add(st, "volume_furni", u.settings.volume_furni);
    add(st, "volume_trax", u.settings.volume_trax);
    add_bool(st, "old_chat", u.settings.old_chat);
    add_bool(st, "block_room_invites", u.settings.block_room_invites);
    add_bool(st, "block_camera_follow", u.settings.block_camera_follow);
    add(st, "ui_flags", u.settings.ui_flags);
    add(st, "chat_color", u.settings.chat_color);
    cJSON_AddItemToObject(o, "settings", st);
    add_ids(o, "ignored", u.ignored);
}

void load(Hotel&, const UserLoading& e) {
    User& u = e.user;
    const cJSON* o = e.record;
    u.set_look(string(o, "look", u.look()));
    u.set_motto(string(o, "motto", u.motto()));
    u.set_gender(string(o, "gender", u.gender()) == "F" ? "F" : "M");
    u.set_home_room(int32(o, "home_room", u.home_room()));
    u.set_credits(int32(o, "credits", u.credits()));
    u.set_pixels(int32(o, "pixels", u.pixels()));
    u.set_points(int32(o, "points", u.points()));
    u.set_respect_points_received(uint32(o, "respect_received", u.respect_points_received()));
    u.set_respect_points_given(uint32(o, "respect_given", u.respect_points_given()));
    u.set_respect_points_to_give(uint32(o, "respect_to_give", u.respect_points_to_give()));
    u.set_pet_respect_points_to_give(uint32(o, "pet_respect_to_give", u.pet_respect_points_to_give()));
    u.set_allow_name_change(boolean(o, "allow_name_change", u.allow_name_change()));
    if (const Rank* rank = find_rank(int32(o, "rank", u.rank().id))) u.set_rank(*rank);
    u.set_achievement_score(int32(o, "achievement_score", u.achievement_score()));
    each_pair(o, "achievements", [&u](int32_t id, int32_t progress) { u.set_achievement_progress(id, progress); });
    each_pair(o, "currencies", [&u](int32_t type, int32_t amount) { u.set_currency(type, amount); });
    u.nux = boolean(o, "nux", u.nux);
    u.created_s = time_s(o, "created", u.created_s);
    u.last_online_s = time_s(o, "last_online", u.last_online_s);
    if (const cJSON* st = item(o, "settings"); cJSON_IsObject(st)) {
        User::ClientSettings& c = u.settings;
        c.volume_system = int32(st, "volume_system", c.volume_system);
        c.volume_furni = int32(st, "volume_furni", c.volume_furni);
        c.volume_trax = int32(st, "volume_trax", c.volume_trax);
        c.old_chat = boolean(st, "old_chat", c.old_chat);
        c.block_room_invites = boolean(st, "block_room_invites", c.block_room_invites);
        c.block_camera_follow = boolean(st, "block_camera_follow", c.block_camera_follow);
        c.ui_flags = int32(st, "ui_flags", c.ui_flags);
        c.chat_color = int32(st, "chat_color", c.chat_color);
    }
    u.ignored.clear();
    each_id(o, "ignored", [&u](int32_t id) {
        if (std::ranges::find(u.ignored, id) == u.ignored.end()) u.ignored.push_back(id);
    });
}

}  // namespace

void listen_user_record(Events& events) {
    events.listen<UserSaving>(save);
    events.listen<UserLoading>(load);
}

}  // namespace hotel
