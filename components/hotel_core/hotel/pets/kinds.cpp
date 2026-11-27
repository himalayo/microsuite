#include "hotel/pets/kinds.hpp"

#include <iterator>
#include <string>
#include <string_view>

namespace hotel {

namespace {

struct Part {
    std::string_view name;
    int32_t rarity;
};

// Arcturus's MonsterplantPet.bodyRarity, from body 1, and colorRarity, from hue 0.
constexpr Part BODIES[] = {{"Blungon", 0}, {"Wailzor", 1},   {"Stumpy", 1},   {"Sunspike", 2},   {"Squarg", 0},     {"Shroomer", 3},
                           {"Zuchinu", 3}, {"Abysswirl", 5}, {"Weggylum", 2}, {"Wystique", 4},   {"Hairbullis", 4}, {"Snozzle", 5}};
constexpr Part COLOURS[] = {{"Aenueus", 0}, {"Griseus", 1}, {"Phoenicus", 2}, {"Viridulus", 1}, {"Cyaneus", 5},   {"Incarnatus", 2},
                            {"Azureus", 4}, {"Atamasc", 4}, {"Amethyst", 3},  {"Fulvus", 0},    {"Cinereus", 3}};

const Part* body_of(int32_t body) { return body >= 1 && body <= int32_t(std::size(BODIES)) ? &BODIES[body - 1] : nullptr; }
const Part* colour_of(int32_t hue) { return hue >= 0 && hue < int32_t(std::size(COLOURS)) ? &COLOURS[hue] : nullptr; }

}  // namespace

int32_t MonsterPlant::rarity() const {
    const Part* b = body_of(body);
    const Part* c = colour_of(hue);
    return b && c ? b->rarity + c->rarity : 0;
}

std::string MonsterPlant::name() const {
    const Part* c = colour_of(hue);
    std::string out(c ? c->name : "Unknownis");
    if (const Part* b = body_of(body)) out.append(" ").append(b->name);
    return out;
}

std::string MonsterPlant::look() const {
    const auto n = [](int32_t v) { return std::to_string(v); };
    return "16 0 FFFFFF 5 0 -1 10 1 " + n(body) + " " + n(hue) + " 2 " + n(mouth) + " " + n(mouth_color) + " 3 " + n(nose) + " " +
           n(nose_color) + " 4 " + n(eyes) + " " + n(eyes_color);
}

}  // namespace hotel
