// Mood lights (Arcturus's InteractionMoodLight): the room keeps three presets (Room::moodlight), and its dimmers show the one in use.
#include <algorithm>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "hotel/common/java.hpp"
#include "hotel/items/interactions/common.hpp"
#include "hotel/items/interactions/interactions.hpp"
#include "hotel/users/users.hpp"

namespace hotel::items::interactions {

namespace {

using java::split;

const Flagged DIMMER{{.usable = Usable::Always, .steps_on_click = false}};

// Arcturus's RoomMoodlightData.
struct MoodPreset {
    int32_t id = 1;
    bool enabled = false, background_only = true;
    std::string colour = "#000000";
    int32_t intensity = 255;

    static std::optional<MoodPreset> parse(std::string_view s) {
        const auto bits = split(s, ',');
        int32_t id = 0, intensity = 0;
        if (bits.size() != 5 || !java::parse_int(bits[1], id) || !java::parse_int(bits[4], intensity)) return std::nullopt;
        return MoodPreset{id, bits[0] == "2", bits[2] == "2", bits[3], intensity};
    }
    std::string str() const {
        return std::string(enabled ? "2" : "1") + "," + std::to_string(id) + "," + (background_only ? "2" : "1") + "," + colour + "," +
               std::to_string(intensity);
    }
};

constexpr int32_t PRESETS = 3;

// The room's presets 1 to 3: each the last saved one with its id, or an unused black one. (Arcturus keeps them in a map by the
// ids they were loaded with and renumbers them as it saves the room; its default data even has two 3s. Plain ids mean the same
// to the client.)
std::vector<MoodPreset> mood_presets(const Room& room) {
    std::vector<MoodPreset> presets;
    for (int32_t i = 1; i <= PRESETS; i++) presets.push_back({.id = i});
    for (const std::string& s : split(room.moodlight, ';'))
        if (const std::optional<MoodPreset> p = MoodPreset::parse(s); p && p->id >= 1 && p->id <= PRESETS) presets[size_t(p->id - 1)] = *p;
    return presets;
}

void save_mood_presets(Room& room, const std::vector<MoodPreset>& presets) {
    room.moodlight.clear();
    for (const MoodPreset& p : presets) room.moodlight += p.str() + ";";
}

// [int32 3][int32 current]([int32 id][int32 background only ? 2 : 1][str colour][int32 intensity])*: Arcturus's MoodLightDataComposer.
class MoodlightDataComposer : public Composer {
public:
    explicit MoodlightDataComposer(std::vector<MoodPreset> presets) : Composer(packets::out::MOODLIGHT_DATA), presets_(std::move(presets)) {}
protected:
    void body(Writer& w) const override {
        w.i32(3);
        auto enabled = std::ranges::find_if(presets_, &MoodPreset::enabled);
        w.i32(enabled != presets_.end() ? enabled->id : 1);
        for (const MoodPreset& p : presets_) w.i32(p.id).i32(p.background_only ? 2 : 1).str(p.colour).i32(p.intensity);
    }
private:
    std::vector<MoodPreset> presets_;
};

}  // namespace

const Interaction& dimmer() { return DIMMER; }

}  // namespace hotel::items::interactions

namespace hotel::items {

using namespace interactions;

bool on_moodlight_settings(Hotel&, Connection& c, Reader&) {
    if (!c.user->room) return true;
    send_to(*c.user, MoodlightDataComposer{mood_presets(*c.user->room)});
    return true;
}

bool on_moodlight_save_settings(Hotel& h, Connection& c, Reader& r) {
    if (!c.user->room) return true;
    User& u = *c.user;
    Room& room = *u.room;
    if (!has_rights(room, u)) return true;
    const int32_t id = r.i32();
    const int32_t background_only = r.i32();
    const std::string colour(r.str());
    const int32_t intensity = r.i32();
    const bool apply = r.boolean();
    if (!r.ok()) return false;
    static constexpr std::string_view COLOURS[] = {"#74F5F5", "#0053F7", "#E759DE", "#EA4532", "#F2F851", "#82F349", "#000000"};
    if (std::ranges::find(COLOURS, colour) == std::end(COLOURS)) return true;
    if (intensity > 0xFF || intensity < 76) return true;  // Arcturus's MIN_BRIGHTNESS, 30% of 255
    std::vector<MoodPreset> presets = mood_presets(room);
    for (MoodPreset& p : presets) {
        if (p.id == id) {
            p.background_only = background_only == 2;
            p.colour = colour;
            p.intensity = intensity;
            if (apply) p.enabled = true;
            for (RoomItem& item : room.items) {
                if (!is(item, DIMMER)) continue;
                item.extradata = p.str();
                update_item(room, item);
            }
        } else if (apply) {
            p.enabled = false;
        }
    }
    save_mood_presets(room, presets);
    h.rooms.changed(room);
    send_to(u, MoodlightDataComposer{std::move(presets)});
    return true;
}

bool on_moodlight_turn_on(Hotel& h, Connection& c, Reader&) {
    // With rights, as saving it. (Arcturus asks only in a group's room, so in any other anyone in it could switch it.)
    if (!c.user->room || !has_rights(*c.user->room, *c.user)) return true;
    Room& room = *c.user->room;
    const std::vector<MoodPreset> presets = mood_presets(room);
    for (RoomItem& item : room.items) {
        if (!is(item, DIMMER)) continue;
        auto enabled = std::ranges::find_if(presets, &MoodPreset::enabled);
        MoodPreset adjusted = enabled != presets.end() ? *enabled : MoodPreset{1, true, true, "#FF00FF", 255};
        if (const auto shown = MoodPreset::parse(item.extradata); shown && shown->enabled) adjusted.enabled = false;
        item.extradata = adjusted.str();
        update_item(room, item);
    }
    h.rooms.changed(room);
    return true;
}

}  // namespace hotel::items
