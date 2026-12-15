// The chat commands' view of the hotel: its API (hotel/api), and nothing else of it. Each helper sends one request and gives its
// answer, read into plain values, to a callback, later, on the commands' own thread (hotel/api/local.hpp): nothing here waits for
// the hotel, nor the hotel for it.
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "hotel/api/local.hpp"

namespace commands {

constexpr int32_t BUBBLE_ALERT = 1;  // Arcturus's RoomChatMessageBubbles.ALERT

struct User {
    int32_t id = 0;
    std::string username;
    int32_t rank = 0;
    bool online = false;
    int32_t room_id = 0;
    bool club = false, can_trade = true, ignore_bots = false, ignore_pets = false;
    int32_t chat_color = 0;
};

struct Room {
    int32_t id = 0, owner_id = 0, group_id = 0, user_count = 0, roller_speed = 0;
    bool loaded = false, move_diagonally = true, hide_wired = false, allow_bots_walk = true;
};

struct Rights {
    bool owner = false, rights = false;
    int32_t group_rights = 0;
};

struct Unit {
    int32_t room_id = 0, unit_id = 0, x = 0, y = 0, head_rotation = 0, body_rotation = 0;
    double z = 0, sit_height = 0;
    bool sitting = false, riding = false, can_force_posture = true;
};

enum class TileState { Open, Blocked, Sit, Lay, Invalid };
struct Tile {
    bool exists = false;
    TileState state = TileState::Invalid;
    int32_t height = 0, relative_height = 0;
    double stack_height = 0;
};

struct Item {
    int32_t id = 0, owner_id = 0;
    std::string interaction;
    bool wall = false;
};

struct Bot {
    int32_t id = 0;
    std::string name;
};

// Texts or settings, by key: "" (or the fallback) for one the hotel does not have.
class Values {
public:
    Values() = default;
    explicit Values(std::vector<std::pair<std::string, std::string>> values) : values_(std::move(values)) {}
    std::string_view get(std::string_view key, std::string_view fallback = "") const {
        for (const auto& [k, v] : values_)
            if (k == key) return v;
        return fallback;
    }

private:
    std::vector<std::pair<std::string, std::string>> values_;
};

template <typename T>
using Then = std::function<void(const std::optional<T>&)>;  // nullopt: not found (or the hotel did not answer)

class Client {
public:
    Client(hotel::api::Api& api, hotel::api::Local::Options options) : api_(api, options) {}
    hotel::api::Local& api() { return api_; }

    // ---- what the hotel answers ----
    void user(int32_t id, Then<User> then);
    // By name, any case: online only, and in that room only when room_id is not 0.
    void user_named(std::string_view name, bool online, int32_t room_id, Then<User> then);
    void has_permission(int32_t user_id, std::string_view permission, std::function<void(bool)> then);
    void room(int32_t id, Then<Room> then);
    void rights(int32_t room_id, int32_t user_id, Then<Rights> then);
    void unit(int32_t user_id, Then<Unit> then);
    void tile(int32_t room_id, int32_t x, int32_t y, Then<Tile> then);  // nullopt: no such room; off the map: exists false
    void items(int32_t room_id, std::function<void(const std::vector<Item>&)> then);
    void bots(int32_t room_id, std::function<void(const std::vector<Bot>&)> then);
    void count_online(std::function<void(int32_t)> then);
    void count_rooms(std::function<void(int32_t)> then);
    void texts(std::vector<std::string> keys, std::function<void(const Values&)> then);
    void settings(std::vector<std::string> keys, std::function<void(const Values&)> then);

    // ---- what the hotel does (nothing answered) ----
    void verdict(uint32_t line_id, bool taken);
    void whisper(int32_t user_id, std::string_view text, std::optional<int32_t> bubble = std::nullopt);
    void alert(int32_t user_id, std::string_view text);
    void show_messages(int32_t user_id, const std::vector<std::string>& messages);
    void send_perks(int32_t user_id);
    void typing(int32_t user_id, bool typing);
    void refresh_status(int32_t user_id);
    void sit(int32_t user_id);
    void stand(int32_t user_id);
    void lie(int32_t user_id);
    void set_body_rotation(int32_t user_id, int32_t rotation);
    void give_effect(int32_t user_id, int32_t effect, std::optional<int64_t> seconds = std::nullopt);
    void give_hand_item(int32_t user_id, int32_t item);
    void pick_up(int32_t room_id, int32_t item_id);
    void reload(int32_t room_id);
    // What is set changes; the rest stays.
    struct RoomChange {
        std::optional<bool> move_diagonally = std::nullopt, hide_wired = std::nullopt, allow_bots_walk = std::nullopt;
        std::optional<int32_t> roller_speed = std::nullopt;
    };
    void set_room(int32_t room_id, const RoomChange& change);
    struct UserChange {
        std::optional<bool> ignore_bots = std::nullopt, ignore_pets = std::nullopt, can_trade = std::nullopt;
    };
    void set_user(int32_t user_id, const UserChange& change);
    void empty_items(int32_t user_id);
    void show_items(int32_t to_user, int32_t of_user);
    void refresh_inventory(int32_t user_id);
    void notify_new_items(int32_t user_id, const std::vector<int32_t>& item_ids);
    void empty_bots(int32_t user_id);
    void show_bots(int32_t user_id);
    void empty_pets(int32_t user_id);
    void show_pets(int32_t user_id);

private:
    hotel::api::Local api_;
};

}  // namespace commands
