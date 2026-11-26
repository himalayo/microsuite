#include "hotel/catalog/catalog.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cstring>

#include "core/config.hpp"
#include "hotel/common/text.hpp"
#include "hotel/protocol/codec.hpp"

namespace hotel::catalog {

using core::resp::Reply;

// ---- reading lines ----

std::string_view Fields::next() {
    if (done_) return {};
    const size_t tab = rest_.find('\t');
    std::string_view f = rest_.substr(0, tab);
    if (tab == std::string_view::npos) {
        rest_ = {};
        done_ = true;
    } else {
        rest_ = rest_.substr(tab + 1);
    }
    return f;
}

namespace {

std::optional<int32_t> to_i32(std::string_view s) {
    int32_t v = 0;
    if (s.empty()) return std::nullopt;
    const auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
    if (ec != std::errc{} || end != s.data() + s.size()) return std::nullopt;
    return v;
}

}  // namespace

std::optional<int32_t> Fields::next_i32() {
    if (done_) return std::nullopt;
    return to_i32(next());
}

std::optional<bool> Fields::next_flag() {
    if (done_) return std::nullopt;
    const std::string_view f = next();
    if (f == "0") return false;
    if (f == "1") return true;
    return std::nullopt;
}

std::vector<std::string_view> java_split(std::string_view s, std::string_view separator) {
    std::vector<std::string_view> parts;
    if (s.empty() || separator.empty()) return {s};
    size_t at = 0;
    while (true) {
        const size_t next = s.find(separator, at);
        parts.push_back(s.substr(at, next == std::string_view::npos ? std::string_view::npos : next - at));
        if (next == std::string_view::npos) break;
        at = next + separator.size();
    }
    while (!parts.empty() && parts.back().empty()) parts.pop_back();
    return parts;
}

// ---- the index ----

std::optional<IndexEntry> IndexEntry::parse(std::string_view line) {
    Fields f(line);
    IndexEntry e;
    const auto depth = f.next_i32(), id = f.next_i32();
    const auto visible = f.next_flag(), enabled = f.next_flag();
    const auto min_rank = f.next_i32();
    const auto club_only = f.next_flag();
    const auto icon = f.next_i32();
    if (!depth || !id || !visible || !enabled || !min_rank || !club_only || !icon || f.done()) return std::nullopt;
    e.caption_save = f.next();
    if (f.done()) return std::nullopt;
    e.caption = f.next();
    if (f.done()) return std::nullopt;
    e.offer_ids = f.next();
    if (!f.done()) return std::nullopt;  // more fields than there should be
    e.depth = *depth, e.id = *id, e.visible = *visible, e.enabled = *enabled, e.min_rank = *min_rank, e.club_only = *club_only;
    e.icon_image = *icon;
    return e;
}

IndexView::IndexView(const Reply& chunks, int32_t rank, bool club) : chunks_(chunks), rank_(rank), club_(club) {
    std::vector<size_t> open;  // open[d]: the index in children_ of the last page seen at depth d
    each_seen([&](const IndexEntry& e) {
        const size_t d = size_t(e.depth);
        if (d == 0)
            top_++;
        else
            children_[open[d - 1]]++;
        open.resize(d + 1);
        open[d] = children_.size();
        children_.push_back(0);
    });
}

// ---- pages ----

std::optional<Page> Page::parse(const Reply& hash) {
    if (hash.type != Reply::Type::Array || hash.items.empty() || hash.items.size() % 2) return std::nullopt;
    Page p;
    std::optional<int32_t> min_rank = 1;
    std::optional<bool> visible = true, enabled = true, club_only = false;
    for (size_t i = 0; i + 1 < hash.items.size(); i += 2) {
        const std::string_view k = hash.items[i].str;
        const std::string& v = hash.items[i + 1].str;
        auto flag = [&v]() -> std::optional<bool> {
            const std::optional<int32_t> n = to_i32(v);
            return n ? std::optional<bool>(*n != 0) : std::nullopt;
        };
        if (k == "layout") p.layout = v;
        else if (k == "min_rank") min_rank = to_i32(v);
        else if (k == "visible") visible = flag();
        else if (k == "enabled") enabled = flag();
        else if (k == "club_only") club_only = flag();
        else if (k == "header") p.header = v;
        else if (k == "teaser") p.teaser = v;
        else if (k == "special") p.special = v;
        else if (k == "text1") p.text1 = v;
        else if (k == "text2") p.text2 = v;
        else if (k == "details") p.details = v;
        else if (k == "text_teaser") p.text_teaser = v;
    }
    if (!min_rank || !visible || !enabled || !club_only) return std::nullopt;
    p.min_rank = *min_rank, p.visible = *visible, p.enabled = *enabled, p.club_only = *club_only;
    return p;
}

namespace {

// Which of the page's images and texts a layout sends, in order.
enum Field : uint8_t { HEADER, TEASER, SPECIAL, TEXT1, TEXT2, DETAILS, TEXT_TEASER, EMPTY };

struct Layout {
    const char* name;  // page_layout
    const char* wire;  // what the client is sent
    std::array<Field, 4> images;
    uint8_t image_count;
    std::array<Field, 4> texts;
    uint8_t text_count;
    // What some write after their texts.
    enum Tail : uint8_t { NONE, ZERO, RECYCLER } tail = NONE;
};

constexpr std::array<Field, 4> HTS = {HEADER, TEASER, SPECIAL};
constexpr std::array<Field, 4> HT = {HEADER, TEASER};
constexpr std::array<Field, 4> H = {HEADER};
constexpr std::array<Field, 4> T_DETAILS_TEASER = {TEXT1, DETAILS, TEXT_TEASER};
constexpr std::array<Field, 4> T_DETAILS_2 = {TEXT1, DETAILS, TEXT2};
constexpr std::array<Field, 4> T_2_TEASER = {TEXT1, TEXT2, TEXT_TEASER};
constexpr std::array<Field, 4> T_2_DETAILS_TEASER = {TEXT1, TEXT2, DETAILS, TEXT_TEASER};
constexpr std::array<Field, 4> T1 = {TEXT1};
constexpr std::array<Field, 4> NO = {};

// Arcturus's CatalogManager.pageDefinitions and the layouts' serialize. frontpage_featured and info_rentables are written apart.
// load_catalog.py leaves out a page whose layout is none of these, as Arcturus does.
constexpr Layout DEFAULT_3X3 = {"default_3x3", "default_3x3", HTS, 3, T_DETAILS_TEASER, 3};
constexpr Layout LAYOUTS[] = {
    DEFAULT_3X3,
    {"frontpage", "frontpage4", HT, 2, T_2_TEASER, 3},
    {"badge_display", "badge_display", HTS, 3, T_DETAILS_TEASER, 3},
    {"spaces_new", "spaces_new", HTS, 3, T_DETAILS_TEASER, 3},
    {"trophies", "trophies", HTS, 3, T_DETAILS_TEASER, 3},
    {"bots", "bots", HT, 2, T_DETAILS_2, 3},
    {"club_buy", "club_buy", HT, 2, NO, 0},
    {"club_gift", "club_gifts", H, 1, T1, 1},
    {"sold_ltd_items", "sold_ltd_items", HTS, 3, NO, 0},
    {"single_bundle", "single_bundle", {HEADER, TEASER, EMPTY}, 3, {TEXT1, DETAILS, TEXT_TEASER, TEXT2}, 4},
    {"room_bundle", "single_bundle", {HEADER, TEASER, EMPTY}, 3, {TEXT1, DETAILS, TEXT_TEASER, TEXT2}, 4},  // a SingleBundle
    {"roomads", "roomads", HT, 2, {TEXT1, TEXT2}, 2},
    {"recycler", "recycler", HT, 2, T1, 1, Layout::RECYCLER},
    // recycler_info falls through to recycler_prizes in Arcturus's switch, which puts it again: it is a RecyclerPrizesLayout.
    {"recycler_info", "recycler_prizes", HTS, 3, T_DETAILS_TEASER, 3},
    {"recycler_prizes", "recycler_prizes", HTS, 3, T_DETAILS_TEASER, 3},
    {"marketplace", "marketplace", NO, 0, NO, 0},
    {"marketplace_own_items", "marketplace_own_items", NO, 0, NO, 0},
    {"info_duckets", "info_duckets", H, 1, T1, 1, Layout::ZERO},
    {"info_pets", "info_pets", HT, 2, {TEXT1, EMPTY, TEXT_TEASER}, 3, Layout::ZERO},
    {"info_loyalty", "info_loyalty", H, 1, T1, 1, Layout::ZERO},
    {"loyalty_vip_buy", "loyalty_vip_buy", HTS, 3, T_DETAILS_TEASER, 3},
    {"guilds", "guild_frontpage", HT, 2, T_DETAILS_TEASER, 3},
    {"guild_furni", "guild_custom_furni", HT, 2, T_DETAILS_TEASER, 3},
    {"guild_forum", "guild_forum", HT, 2, T_DETAILS_TEASER, 3},
    {"pets", "pets", HT, 2, T_2_DETAILS_TEASER, 4},
    {"pets2", "pets2", HT, 2, T_2_DETAILS_TEASER, 4},
    {"pets3", "pets3", HT, 2, T_2_DETAILS_TEASER, 4},
    {"soundmachine", "soundmachine", HT, 2, {TEXT1, DETAILS}, 2},
    {"default_3x3_color_grouping", "default_3x3_color_grouping", HTS, 3, T_DETAILS_TEASER, 3},
    {"recent_purchases", "default_3x3", HTS, 3, T_DETAILS_TEASER, 3},
    {"petcustomization", "petcustomization", HTS, 3, T_DETAILS_TEASER, 3},
    {"vip_buy", "vip_buy", HTS, 3, T_DETAILS_TEASER, 3},
    {"builders_club_addons", "builders_club_addons", HTS, 3, T_DETAILS_TEASER, 3},
    {"builders_club_frontpage", "builders_club_frontpage", HTS, 3, T_DETAILS_TEASER, 3},
    {"builders_club_loyalty", "builders_club_loyalty", HTS, 3, T_DETAILS_TEASER, 3},
    {"monkey", "monkey", HTS, 3, T_DETAILS_TEASER, 3},
    {"niko", "monkey", HTS, 3, T_DETAILS_TEASER, 3},
    {"mad_money", "mad_money", HT, 2, {TEXT1, TEXT2}, 2},
};

std::string_view field_of(const Page& p, Field f) {
    switch (f) {
        case HEADER: return p.header;
        case TEASER: return p.teaser;
        case SPECIAL: return p.special;
        case TEXT1: return p.text1;
        case TEXT2: return p.text2;
        case DETAILS: return p.details;
        case TEXT_TEASER: return p.text_teaser;
        case EMPTY: break;
    }
    return {};
}

}  // namespace

void write_layout(Writer& w, const Page& p) {
    if (p.layout == "frontpage_featured") {
        const std::vector<std::string_view> teasers = java_split(p.teaser, ";"), specials = java_split(p.special, ";");
        w.str("frontpage_featured").i32(int32_t(1 + teasers.size() + specials.size())).str(p.header);
        for (std::string_view s : teasers) w.str(s);
        for (std::string_view s : specials) w.str(s);
        w.i32(3).str(p.text1).str(p.details).str(p.text_teaser);
        return;
    }
    if (p.layout == "info_rentables") {
        const std::vector<std::string_view> data = java_split(p.text1, "||");
        w.str("info_rentables").i32(1).str(p.header).i32(int32_t(data.size()));
        for (std::string_view d : data) w.str(d);
        w.i32(0);
        return;
    }
    const Layout* layout = &DEFAULT_3X3;
    for (const Layout& l : LAYOUTS)
        if (p.layout == l.name) layout = &l;
    w.str(layout->wire).i32(layout->image_count);
    for (uint8_t i = 0; i < layout->image_count; i++) w.str(field_of(p, layout->images[i]));
    w.i32(layout->text_count);
    for (uint8_t i = 0; i < layout->text_count; i++) w.str(field_of(p, layout->texts[i]));
    if (layout->tail == Layout::ZERO) w.i32(0);
    if (layout->tail == Layout::RECYCLER) w.i32(-1).boolean(false);
}

// ---- offers ----

std::optional<Offer> Offer::parse(std::string_view line) {
    Fields f(line);
    Offer o;
    const auto id = f.next_i32(), page = f.next_i32();
    o.name = f.next();
    const auto credits = f.next_i32(), points = f.next_i32(), points_type = f.next_i32(), amount = f.next_i32(),
               stack = f.next_i32();
    const auto club_only = f.next_flag(), bulk = f.next_flag(), allow_gift = f.next_flag();
    const auto offer_id = f.next_i32();
    if (!id || !page || !credits || !points || !points_type || !amount || !stack || !club_only || !bulk || !allow_gift || !offer_id)
        return std::nullopt;
    o.extradata = f.next();  // the last field when there are no products
    o.id = *id, o.page_id = *page, o.credits = *credits, o.points = *points, o.points_type = *points_type, o.amount = *amount;
    o.limited_stack = *stack, o.club_only = *club_only, o.bulk = *bulk, o.allow_gift = *allow_gift, o.offer_id = *offer_id;
    while (!f.done()) {
        Product p;
        const auto def = f.next_i32(), n = f.next_i32();
        const std::string_view type = f.next();
        const auto sprite = f.next_i32();
        p.name = f.next();
        p.interaction = f.next();
        const auto male = f.next_i32(), female = f.next_i32();
        if (!def || !n || !sprite || !male || !female) return std::nullopt;  // and a product cut short has a field missing
        // FurnitureType.fromString: one of its letters, in either case; anything else is a floor item.
        const char t = type.size() == 1 ? char(std::tolower(uint8_t(type[0]))) : 's';
        p.type = t && std::strchr("siebrhp", t) ? t : 's';
        p.definition_id = *def, p.amount = *n, p.sprite_id = *sprite, p.effect_male = *male, p.effect_female = *female;
        o.products.push_back(p);
    }
    return o;
}

namespace {

bool contains(std::string_view s, std::string_view part) { return s.find(part) != std::string_view::npos; }

// The product's extra parameter, as CatalogItem.serialize picks it.
std::string_view extra_param(const Offer& o, const Product& p) {
    if (contains(o.name, "wallpaper_single") || contains(o.name, "floor_single") || contains(o.name, "landscape_single")) {
        const std::vector<std::string_view> parts = java_split(o.name, "_");
        return parts.size() > 2 ? parts[2] : std::string_view{};  // where Arcturus's [2] would throw
    }
    if (p.type == 'r') {
        if (contains(p.name, "bot"))
            for (std::string_view s : java_split(o.extradata, ";"))
                if (s.starts_with("figure:")) return s.substr(7);
        return o.extradata;
    }
    if (text::iequals(p.name, "poster") || o.name.starts_with("SONG ")) return o.extradata;
    return {};
}

}  // namespace

void write_offer(Writer& w, const Offer& o, int32_t sold, bool on_page) {
    w.i32(o.id).str(o.name).boolean(false).i32(o.credits).i32(o.points).i32(o.points_type).boolean(o.allow_gift);
    w.i32(int32_t(o.products.size()));
    for (const Product& p : o.products) {
        const char type[2] = {p.type, 0};
        w.str(type);
        if (p.type == 'b') {
            w.str(p.name);
            continue;
        }
        w.i32(p.sprite_id).str(extra_param(o, p)).i32(p.amount).boolean(o.limited());
        if (o.limited()) w.i32(o.limited_stack).i32(int32_t(std::clamp<int64_t>(int64_t(o.limited_stack) - sold, INT32_MIN, INT32_MAX)));
    }
    w.i32(o.club_only ? 1 : 0).boolean(o.bulk);
    if (!on_page) return;
    w.boolean(false);
    std::string image(o.name);
    image += ".png";
    w.str(image);
}

std::optional<PurchaseEntry> PurchaseEntry::parse(std::string_view value) {
    Fields f(value);
    PurchaseEntry e;
    const auto rank = f.next_i32();
    if (!rank || f.done()) return std::nullopt;
    e.page_layout = f.next();
    if (f.done()) return std::nullopt;
    const size_t at = size_t(e.page_layout.data() + e.page_layout.size() + 1 - value.data());
    std::optional<Offer> o = Offer::parse(value.substr(at));
    if (!o) return std::nullopt;
    e.page_min_rank = *rank;
    e.offer = std::move(*o);
    return e;
}

size_t max_chunks() { return core::MAX_OUT_PACKET / CHUNK + 1; }

// ---- the front page ----

std::optional<Featured> Featured::parse(std::string_view line) {
    Fields f(line);
    Featured x;
    const auto slot = f.next_i32();
    x.caption = f.next();
    x.image = f.next();
    const auto type = f.next_i32();
    x.value = f.next();
    if (f.done()) return std::nullopt;
    const auto expire = f.next_i32();
    if (!slot || !type || *type < 0 || *type > 2 || !expire || !f.done()) return std::nullopt;
    x.slot = *slot, x.type = *type, x.expire = *expire;
    return x;
}

}  // namespace hotel::catalog
