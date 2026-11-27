#include "hotel/pets/types.hpp"

#include <charconv>
#include <system_error>

#include "platform/platform.hpp"
#include "core/redis.hpp"

namespace hotel {

namespace {

const char* TAG = "pets";

// pet_vocals' type for each PetVocal, as the table spells it in capitals.
constexpr std::string_view VOCALS[] = {"GENERIC_HAPPY", "GENERIC_SAD", "GENERIC_NEUTRAL", "TIRED", "SLEEPING", "HUNGRY", "THIRSTY",
                                       "LEVEL_UP"};
static_assert(std::size(VOCALS) == size_t(PetVocal::Count));

// Java's String.split: the parts between each sep, the trailing empty ones dropped; "" is [""].
std::vector<std::string> split(std::string_view s, char sep) {
    std::vector<std::string> out;
    for (size_t at = 0;;) {
        const size_t next = s.find(sep, at);
        out.emplace_back(s.substr(at, next == std::string_view::npos ? std::string_view::npos : next - at));
        if (next == std::string_view::npos) break;
        at = next + 1;
    }
    while (out.size() > 1 && out.back().empty()) out.pop_back();
    return out;
}

bool number(std::string_view s, int32_t& out) {
    const auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), out);
    return ec == std::errc{} && end == s.data() + s.size();
}

}  // namespace

std::shared_ptr<const PetType> PetType::parse(int32_t type, const core::resp::Reply& reply) {
    if (reply.type != core::resp::Reply::Type::Array || reply.items.empty()) return nullptr;
    auto t = std::make_shared<PetType>();
    t->type = type;
    for (size_t i = 0; i + 1 < reply.items.size(); i += 2) {
        const std::string_view field = reply.items[i].str;
        const std::string& value = reply.items[i + 1].str;
        if (field == "name") {
            t->name = value;
        } else if (field == "races") {
            t->race_count = int32_t(split(value, ';').size());
        } else if (field == "random") {
            t->random_actions = split(value, ';');
        } else if (field == "happy") {
            t->happy_actions = split(value, ';');
        } else if (field == "tired") {
            t->sad_actions = split(value, ';');
        } else if (field == "commands") {
            for (const std::string& c : split(value, ',')) {
                const size_t colon = c.find(':');
                PetCommandLevel command;
                if (colon != std::string::npos && number(std::string_view(c).substr(0, colon), command.id) &&
                    number(std::string_view(c).substr(colon + 1), command.level))
                    t->commands.push_back(command);
            }
        } else if (field.starts_with("vocal:")) {
            for (size_t v = 0; v < std::size(VOCALS); v++)
                if (field.substr(6) == VOCALS[v])
                    for (std::string& m : split(value, '\n'))
                        if (!m.empty()) t->vocals[v].push_back(std::move(m));
        }
    }
    return t;
}

PetTypeStore::Type PetTypeStore::find(int32_t type) const {
    const auto it = cache_.find(type);
    return it == cache_.end() ? nullptr : it->second.lock();
}

bool PetTypeStore::fetch(int32_t type, Done done) {
    if (Type t = find(type)) {
        done(true, std::move(t));
        return true;
    }
    return core::redis::query({{"HGETALL", pet_type_key(type)}}, [this, type, done = std::move(done)](core::redis::Result& r) {
        if (!r.ok || r.replies.empty()) return done(false, nullptr);
        Type t = find(type);  // fetched meanwhile by someone else
        if (!t) {
            t = PetType::parse(type, r.replies[0]);
            if (t) {
                std::erase_if(cache_, [](const auto& e) { return e.second.expired(); });
                cache_[type] = t;
            } else {
                LOGW(TAG, "%s is not a pet type", pet_type_key(type).c_str());
            }
        }
        done(true, std::move(t));
    });
}

}  // namespace hotel
