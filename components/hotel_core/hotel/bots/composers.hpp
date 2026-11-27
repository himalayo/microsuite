// What the client is told of bots, as Arcturus composes it.
#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>

#include "hotel/bots/bot.hpp"
#include "hotel/protocol/codec.hpp"
#include "hotel/protocol/composer.hpp"
#include "hotel/protocol/packets.hpp"
#include "hotel/rooms/composers.hpp"
#include "hotel/rooms/rooms.hpp"

namespace hotel {

namespace detail {
// A bot as the inventory shows it: id, name, motto, gender's first letter in lower case, figure.
inline void write_inventory_bot(Writer& w, const Bot& b) {
    w.i32(b.id).str(b.name).str(b.motto).str(b.gender == "F" ? "f" : "m").str(b.figure);
}
}  // namespace detail

class BotInventoryComposer : public Composer {
public:
    explicit BotInventoryComposer(std::span<Bot* const> bots) : Composer(packets::out::BOT_INVENTORY), bots_(bots) {}
protected:
    void body(Writer& w) const override {
        w.i32(int32_t(bots_.size()));
        for (const Bot* b : bots_) detail::write_inventory_bot(w, *b);
    }
private:
    std::span<Bot* const> bots_;
};

// A bot into the inventory (Arcturus's AddBotComposer), which opens it.
class BotAddedComposer : public Composer {
public:
    explicit BotAddedComposer(const Bot& b) : Composer(packets::out::BOT_ADDED), b_(b) {}
protected:
    void body(Writer& w) const override {
        detail::write_inventory_bot(w, b_);
        w.boolean(true);
    }
private:
    const Bot& b_;
};

class BotRemovedComposer : public Composer {
public:
    explicit BotRemovedComposer(int32_t id) : Composer(packets::out::BOT_REMOVED), id_(id) {}
protected:
    void body(Writer& w) const override { w.i32(id_); }
private:
    int32_t id_;
};

// BotErrorComposer's codes.
enum class BotError : int32_t { MaxBots = 2, TileNotFree = 3, NameNotAccepted = 4 };

class BotErrorComposer : public Composer {
public:
    explicit BotErrorComposer(BotError e) : Composer(packets::out::BOT_ERROR), e_(e) {}
protected:
    void body(Writer& w) const override { w.i32(int32_t(e_)); }
private:
    BotError e_;
};

// A bot's skill as its settings show it (Arcturus's BotSettingsComposer): the bot by its negated id, the skill, and its text: the
// chat lines with whether it says them of itself, how often and at random; its name; its motto. Others have none.
class BotSettingsComposer : public Composer {
public:
    BotSettingsComposer(const Bot& b, int32_t skill) : Composer(packets::out::BOT_SETTINGS), b_(b), skill_(skill) {}
protected:
    void body(Writer& w) const override {
        w.i32(-b_.id).i32(skill_);
        switch (skill_) {
            case 2: {
                std::string data;
                if (b_.chat_lines.empty()) data = "${bot.skill.chatter.configuration.text.placeholder}";  // Bot.NO_CHAT_SET
                for (const std::string& line : b_.chat_lines) data += line + "\r";
                data += std::string(";#;") + (b_.chat_auto ? "true" : "false") + ";#;" + std::to_string(b_.chat_delay) + ";#;" +
                        (b_.chat_random ? "true" : "false");
                w.str(data);
                break;
            }
            case 5: w.str(b_.name); break;
            case 9: w.str(b_.motto); break;
            default: w.str(""); break;  // Arcturus writes nothing for a skill it does not know, which Nitro could not read
        }
    }
private:
    const Bot& b_;
    int32_t skill_;
};

// A bot shown in its room.
struct ShownBot {
    const Bot& bot;
    const RoomUnit& unit;
    std::string_view owner_name;
};

// Bots as RoomUsersComposer shows them (unit type 4): the bot by its negated id, its unit, gender in capitals, owner, and the ten
// skills Arcturus offers every bot.
class RoomBotsComposer : public Composer {
public:
    explicit RoomBotsComposer(std::span<const ShownBot> bots) : Composer(packets::out::ROOM_USERS), bots_(bots) {}
protected:
    void body(Writer& w) const override {
        w.i32(int32_t(bots_.size()));
        for (const ShownBot& s : bots_) {
            w.i32(-s.bot.id).str(s.bot.name).str(s.bot.motto).str(s.bot.figure);
            w.i32(s.unit.id).i32(s.unit.x).i32(s.unit.y).str(height_string(s.unit.z)).i32(s.unit.body_rotation);
            w.i32(4).str(s.bot.gender).i32(s.bot.owner_id).str(s.owner_name);
            w.i32(10);
            for (int16_t skill = 0; skill < 10; skill++) w.i16(skill);
        }
    }
private:
    std::span<const ShownBot> bots_;
};

}  // namespace hotel
