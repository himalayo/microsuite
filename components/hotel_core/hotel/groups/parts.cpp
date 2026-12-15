#include "hotel/groups/parts.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/redis.hpp"
#include "hotel/hotel.hpp"
#include "hotel/protocol/composer.hpp"
#include "hotel/protocol/packets.hpp"
#include "platform/platform.hpp"

namespace hotel {

namespace {

const char* TAG = "groups";

constexpr std::array<const char*, 5> TYPES = {"base", "symbol", "base_color", "symbol_color", "background_color"};

std::string parts_key(const char* type) { return std::string("group_parts:") + type; }

// A part as the reply has it: views into the HGETALL's strings, which outlive it (the packet is written before the reply goes).
// Nothing is copied: on the board, the reply, a copy by id and a list of that copy, 480 parts each, ran the heap out.
struct Part {
    int32_t id = 0;
    std::string_view first, second;
};

// An HGETALL of a group_parts hash, by id: "first|second" each. Fields that are not ids are left out; of a repeated id, the last.
std::vector<Part> read_parts(const core::resp::Reply& reply) {
    std::vector<Part> parts;
    if (reply.type != core::resp::Reply::Type::Array) return parts;
    parts.reserve(reply.items.size() / 2);
    for (size_t i = 0; i + 1 < reply.items.size(); i += 2) {
        const std::string& field = reply.items[i].str;
        int32_t id = 0;
        const auto [end, ec] = std::from_chars(field.data(), field.data() + field.size(), id);
        if (ec != std::errc{} || end != field.data() + field.size()) continue;
        const std::string_view value = reply.items[i + 1].str;
        const size_t bar = value.find('|');
        parts.push_back({id, value.substr(0, bar), bar == std::string_view::npos ? std::string_view{} : value.substr(bar + 1)});
    }
    // By id, the last of a repeated one kept (a hash has none; what a map by id did).
    std::stable_sort(parts.begin(), parts.end(), [](const Part& x, const Part& y) { return x.id < y.id; });
    const auto last = std::unique(parts.rbegin(), parts.rend(), [](const Part& x, const Part& y) { return x.id == y.id; });
    parts.erase(parts.begin(), last.base());
    return parts;
}

// [int32 n]([int32 id][str image][str image])* for bases and symbols, then [int32 n]([int32 id][str colour])* for the base, symbol
// and background colours. Each list by id (Arcturus's are hash maps', in no order).
class GroupPartsComposer : public Composer {
public:
    explicit GroupPartsComposer(const std::array<std::vector<Part>, 5>& parts) : Composer(packets::out::GROUP_PARTS), parts_(parts) {}

protected:
    void body(Writer& w) const override {
        for (size_t t = 0; t < parts_.size(); t++) {
            w.i32(int32_t(parts_[t].size()));
            for (const Part& p : parts_[t]) {
                w.i32(p.id).str(p.first);
                if (t < 2) w.str(p.second);
            }
        }
    }

private:
    const std::array<std::vector<Part>, 5>& parts_;
};

std::map<int32_t, std::string> colours(const core::resp::Reply& reply) {
    std::map<int32_t, std::string> out;
    for (const Part& p : read_parts(reply)) out[p.id] = std::string(p.first);
    return out;
}

}  // namespace

void load_group_colours(Hotel& h) {
    GroupColours& c = h.groups.colours;
    if (c.loaded() || c.loading) return;
    c.loading = true;
    const bool queued = core::redis::query({{"HGETALL", parts_key("symbol_color")}, {"HGETALL", parts_key("background_color")}},
                                           [&h](core::redis::Result& r) {
                                               GroupColours& c = h.groups.colours;
                                               c.loading = false;
                                               if (!r.ok || r.replies.size() != 2) {
                                                   LOGW(TAG, "could not read the group colours: groups show none until then");
                                                   return;
                                               }
                                               c.set(colours(r.replies[0]), colours(r.replies[1]));
                                           });
    if (!queued) c.loading = false;
}

void send_badge_parts(Hotel& h, User& u) {
    std::vector<core::redis::Command> commands;
    for (const char* type : TYPES) commands.push_back({"HGETALL", parts_key(type)});
    query_for(h, u, std::move(commands), [](Hotel&, User& u, core::redis::Result& r) {
        if (!r.ok || r.replies.size() != TYPES.size()) return;  // Redis down: no editor (Arcturus holds the parts in memory)
        std::array<std::vector<Part>, 5> parts;
        for (size_t t = 0; t < parts.size(); t++) parts[t] = read_parts(r.replies[t]);
        send_to(u, GroupPartsComposer{parts});
    });
}

}  // namespace hotel
