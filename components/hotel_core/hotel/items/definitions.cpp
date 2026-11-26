#include "hotel/items/definitions.hpp"

#include "hotel/items/interaction.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <limits>
#include <system_error>
#include <unordered_map>
#include <utility>

#include "platform/platform.hpp"

namespace hotel::items {

// Not constexpr, and never defined: field() reaching it does not build.
size_t no_such_field();

namespace {

const char* TAG = "items";

// The field's index in FIELDS, at compile time, so a misspelt name does not build (the board has no exceptions to throw).
consteval size_t field(std::string_view name) {
    for (size_t i = 0; i < FIELDS.size(); i++)
        if (FIELDS[i] == name) return i;
    return no_such_field();
}

bool parse_int(std::string_view s, int32_t& out, int32_t lo = std::numeric_limits<int32_t>::min(),
               int32_t hi = std::numeric_limits<int32_t>::max()) {
    int32_t v = 0;
    const auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
    if (ec != std::errc{} || end != s.data() + s.size() || v < lo || v > hi) return false;
    out = v;
    return true;
}

bool parse_short(std::string_view s, int32_t& out) {
    return parse_int(s, out, std::numeric_limits<int16_t>::min(), std::numeric_limits<int16_t>::max());
}

bool parse_flag(std::string_view s, bool& out) {
    int32_t v = 0;
    if (!parse_int(s, v)) return false;
    out = v != 0;
    return true;
}

// A finite decimal number, all of s, with a sign or not.
bool parse_double(std::string_view s, double& out) {
    if (s.size() > 1 && s[0] == '+' && s[1] != '-') s.remove_prefix(1);
    double v = 0;
    const auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), v, std::chars_format::general);
    if (ec != std::errc{} || end != s.data() + s.size() || !std::isfinite(v)) return false;
    out = v;
    return true;
}

// As Java's String.split on a one-character separator: the parts, with the empty ones at the end dropped.
std::vector<std::string_view> split(std::string_view s, char sep) {
    std::vector<std::string_view> parts;
    for (size_t start = 0;;) {
        const size_t end = s.find(sep, start);
        parts.push_back(s.substr(start, end == std::string_view::npos ? std::string_view::npos : end - start));
        if (end == std::string_view::npos) break;
        start = end + 1;
    }
    while (!parts.empty() && parts.back().empty()) parts.pop_back();
    return parts;
}

// Arcturus's: vending_ids.replace(";", ",").split(","), each part Integer.valueOf(part.replace(" ", "")).
bool parse_vending(std::string_view s, std::vector<int32_t>& out) {
    std::string commas(s);
    std::replace(commas.begin(), commas.end(), ';', ',');
    for (std::string_view part : split(commas, ',')) {
        std::string digits;
        for (char ch : part)
            if (ch != ' ') digits += ch;
        std::string_view d = digits;
        if (d.size() > 1 && d[0] == '+') d.remove_prefix(1);  // Integer.valueOf takes a sign
        int32_t id;
        if (!parse_int(d, id)) return false;
        out.push_back(id);
    }
    return true;
}

// Arcturus's: when multiheight has a ';', split(";"), each part Double.parseDouble, which ignores what is around the number up to
// and including spaces.
bool parse_heights(std::string_view s, std::vector<double>& out) {
    if (s.find(';') == std::string_view::npos) return true;
    for (std::string_view part : split(s, ';')) {
        while (!part.empty() && uint8_t(part.front()) <= ' ') part.remove_prefix(1);
        while (!part.empty() && uint8_t(part.back()) <= ' ') part.remove_suffix(1);
        double h;
        if (!parse_double(part, h)) return false;
        out.push_back(h);
    }
    return true;
}

FurnitureType parse_type(std::string_view s) {
    if (s.size() != 1) return FurnitureType::Floor;
    switch (s[0]) {
        case 'S': case 's': return FurnitureType::Floor;
        case 'I': case 'i': return FurnitureType::Wall;
        case 'E': case 'e': return FurnitureType::Effect;
        case 'B': case 'b': return FurnitureType::Badge;
        case 'R': case 'r': return FurnitureType::Robot;
        case 'H': case 'h': return FurnitureType::HabboClub;
        case 'P': case 'p': return FurnitureType::Pet;
        default: return FurnitureType::Floor;
    }
}

}  // namespace

core::redis::Command definition_query(int32_t id) {
    core::redis::Command c = {"HMGET", definition_key(id)};
    for (std::string_view f : FIELDS) c.emplace_back(f);
    return c;
}

bool ItemDefinition::is_unknown(const core::resp::Reply& reply) {
    return reply.type == core::resp::Reply::Type::Array && reply.items.size() == FIELDS.size() &&
           std::all_of(reply.items.begin(), reply.items.end(),
                       [](const core::resp::Reply& r) { return r.type == core::resp::Reply::Type::Nil; });
}

std::shared_ptr<const ItemDefinition> ItemDefinition::parse(int32_t id, const core::resp::Reply& reply) {
    if (reply.type != core::resp::Reply::Type::Array || reply.items.size() != FIELDS.size()) return nullptr;
    for (const core::resp::Reply& r : reply.items)
        if (!r.is_bulk()) return nullptr;
    auto v = [&](size_t i) -> std::string_view { return reply.items[i].str; };

    auto d = std::make_shared<ItemDefinition>();
    d->id_ = id;
    d->public_name_ = v(field("public_name"));
    d->name_ = v(field("item_name"));
    d->type_ = parse_type(v(field("type")));
    d->custom_params_ = v(field("customparams"));
    d->clothing_on_walk_ = v(field("clothing_on_walk"));
    for (char ch : v(field("interaction_type"))) d->interaction_ += (ch >= 'A' && ch <= 'Z') ? char(ch - 'A' + 'a') : ch;
    d->interaction_traits_ = &interaction_for(d->interaction_);
    const bool ok =
        parse_int(v(field("sprite_id")), d->sprite_id_) && parse_short(v(field("width")), d->width_) &&
        parse_short(v(field("length")), d->length_) && parse_double(v(field("stack_height")), d->height_) &&
        parse_flag(v(field("allow_stack")), d->allow_stack_) && parse_flag(v(field("allow_sit")), d->allow_sit_) &&
        parse_flag(v(field("allow_lay")), d->allow_lay_) && parse_flag(v(field("allow_walk")), d->allow_walk_) &&
        parse_flag(v(field("allow_gift")), d->allow_gift_) && parse_flag(v(field("allow_trade")), d->allow_trade_) &&
        parse_flag(v(field("allow_recycle")), d->allow_recycle_) &&
        parse_flag(v(field("allow_marketplace_sell")), d->allow_marketplace_) &&
        parse_flag(v(field("allow_inventory_stack")), d->allow_inventory_stack_) &&
        parse_short(v(field("interaction_modes_count")), d->state_count_) &&
        parse_vending(v(field("vending_ids")), d->vending_ids_) && parse_heights(v(field("multiheight")), d->multi_heights_) &&
        parse_short(v(field("effect_id_male")), d->effect_male_) && parse_short(v(field("effect_id_female")), d->effect_female_);
    if (!ok) return nullptr;
    if (d->height_ == 0) d->height_ = 1e-6;  // Arcturus's: something with no height still has one
    return d;
}

Definition DefinitionStore::find(int32_t id) const {
    const auto it = cache_.find(id);
    return it == cache_.end() ? nullptr : it->second.lock();
}

Definition DefinitionStore::cache(Definition definition) {
    if (!definition) return nullptr;
    auto& slot = cache_[definition->id()];
    if (Definition held = slot.lock()) return held;
    slot = definition;
    if (cache_.size() >= sweep_at_) {
        std::erase_if(cache_, [](const auto& entry) { return entry.second.expired(); });
        sweep_at_ = std::max<size_t>(64, cache_.size() * 2);
    }
    return definition;
}

size_t DefinitionStore::cached() const {
    return size_t(std::count_if(cache_.begin(), cache_.end(), [](const auto& entry) { return !entry.second.expired(); }));
}

bool DefinitionStore::fetch(std::vector<int32_t> ids, Done done) {
    std::vector<Definition> found(ids.size());
    std::vector<int32_t> missing;  // each id once
    std::unordered_map<int32_t, size_t> asked;
    for (size_t i = 0; i < ids.size(); i++) {
        found[i] = find(ids[i]);
        if (!found[i] && asked.emplace(ids[i], missing.size()).second) missing.push_back(ids[i]);
    }
    if (missing.empty()) {
        done(true, found);
        return true;
    }
    std::vector<core::redis::Command> commands;
    commands.reserve(missing.size());
    for (int32_t id : missing) commands.push_back(definition_query(id));
    return core::redis::query(std::move(commands), [this, ids = std::move(ids), missing = std::move(missing), found = std::move(found),
                                                    done = std::move(done)](core::redis::Result& r) mutable {
        // Held here until found has them: the cache does not keep them on its own.
        std::unordered_map<int32_t, Definition> fetched;
        if (r.ok) {
            for (size_t k = 0; k < missing.size() && k < r.replies.size(); k++) {
                if (Definition d = ItemDefinition::parse(missing[k], r.replies[k]))
                    fetched[missing[k]] = cache(std::move(d));
                else if (!ItemDefinition::is_unknown(r.replies[k]))
                    LOGW(TAG, "%s is not a furniture definition", definition_key(missing[k]).c_str());
            }
        }
        for (size_t i = 0; i < ids.size(); i++) {
            if (found[i]) continue;
            if (const auto it = fetched.find(ids[i]); it != fetched.end()) found[i] = it->second;
        }
        done(r.ok, found);
    });
}

}  // namespace hotel::items
