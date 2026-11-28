// A bot (Arcturus's bots rows and Bot): a figure its owner keeps in their inventory or places in a room, where it says its chat lines
// and, let free, wanders about. Kept by id in the BotStore (Hotel::bots), saved one record each (hotel/persist).
#pragma once

#include <algorithm>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace hotel {

// Arcturus's bot classes, by the type its rows name. (Its weapons_dealer has none, so such a bot is never loaded.)
enum class BotType : uint8_t { Generic, Bartender, VisitorLog };
std::optional<BotType> bot_type_named(std::string_view name);
std::string_view bot_type_name(BotType t);

inline constexpr int32_t BOT_BUBBLE = 31;                // RoomChatMessageBubbles.BOT_RENTABLE, the bots table's default
inline constexpr int32_t BOT_CHAT_DELAY_MIN = 5;         // hotel.bot.chat.minimum.interval
inline constexpr int32_t BOT_CHAT_DELAY_MAX = 604800;    // hotel.bot.max.chatdelay
inline constexpr size_t BOT_CHAT_LENGTH_MAX = 120;       // hotel.bot.max.chatlength: of all its lines together
inline constexpr size_t BOT_NAME_MAX = 15;               // hotel.bot.max.namelength
inline constexpr size_t MAX_BOTS_IN_INVENTORY = 25;      // hotel.bots.max.inventory
inline constexpr int32_t MAX_BOTS_IN_ROOM = 10;          // hotel.max.bots.room

// What a bot does of its own while in a room, not saved: when it next speaks and walks, and which line it says next.
struct BotLife {
    int64_t chat_after_s = 0;  // Arcturus's chatTimeOut: from when it was loaded, or its delay last set
    int64_t walk_after_s = 0;  // its unit's walkTimeOut
    size_t next_line = 0;      // lastChatIndex
};

struct Bot {
    int32_t id = 0;
    int32_t owner_id = 0;
    int32_t room_id = 0;  // 0: in its owner's inventory
    std::string name, motto, figure;
    std::string gender = "M";  // "M" or "F"
    // Where it stands in its room, as saved; its unit has where it is now.
    int32_t x = 0, y = 0;
    double z = 0;
    int32_t rotation = 0;
    std::vector<std::string> chat_lines;  // as Arcturus splits its chat_lines: an empty column is one empty line
    bool chat_auto = true, chat_random = true;
    int32_t chat_delay = 5;  // seconds between lines
    int32_t dance = 0;       // its unit's DanceType
    bool walks = false;      // freeroam: wanders about the room
    BotType type = BotType::Generic;
    int32_t effect = 0;
    int32_t bubble = BOT_BUBBLE;
    BotLife life;
};

class BotStore {
public:
    // on_bot(id) after a bot is changed; hotel/persist saves it from it.
    explicit BotStore(std::function<void(int32_t)> on_bot = {}) : on_bot_(std::move(on_bot)) {}
    BotStore(const BotStore&) = delete;
    BotStore& operator=(const BotStore&) = delete;

    Bot* find(int32_t id) {
        const auto it = bots_.find(id);
        return it == bots_.end() ? nullptr : &it->second;
    }
    // The owner's bots in their inventory, and the bots in a room, by id.
    std::vector<Bot*> inventory_of(int32_t owner_id);
    std::vector<Bot*> in_room(int32_t room_id);
    size_t inventory_size(int32_t owner_id) const;
    void changed(const Bot& b) {
        if (on_bot_) on_bot_(b.id);
    }
    size_t size() const { return bots_.size(); }

    // ---- for hotel/persist ----
    // A saved bot made again with its saved id, to fill in; nullptr when the id is taken or not positive, or the bots are as many as
    // they may be (core::MAX_BOTS).
    Bot* restore(int32_t id);
    // The bot gone for good (on_bot tells the saver).
    void remove(int32_t id) {
        if (bots_.erase(id) && on_bot_) on_bot_(id);
    }
    int32_t next_id() const { return next_id_; }
    void reserve_ids(int32_t next) { next_id_ = std::max(next_id_, next); }

private:
    std::function<void(int32_t)> on_bot_;
    std::map<int32_t, Bot> bots_;
    int32_t next_id_ = 1;
};

}  // namespace hotel
