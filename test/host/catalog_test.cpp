// host_test: link hotel_core, own redis
// Host tests for the catalog (hotel/catalog): reading what scripts/load_catalog.py writes, the index and its filtering, the layouts
// and offers as Arcturus serializes them, the bulk discount, and showing and buying from fake_redis.hpp's Redis. Run with
// scripts/host_test.sh.
#include <cstdio>
#include <string>
#include <vector>

#include "fake_redis.hpp"
#include "helpers.hpp"
#include "hotel/catalog/catalog.hpp"
#include "hotel/catalog/composers.hpp"
#include "hotel/catalog/purchase.hpp"
#include "hotel/users/club.hpp"

using core::resp::Reply;
using hotel::catalog::IndexView;
using hotel::catalog::Offer;

namespace {

std::vector<uint8_t> written(auto&& write) {
    hotel::Writer m = hotel::Writer::measuring();
    write(m);
    std::vector<uint8_t> b(m.size());
    hotel::Writer w{b};
    write(w);
    CHECK(w.ok());
    return b;
}

BodyReader from_start(const std::vector<uint8_t>& b) {
    BodyReader r{b};
    r.pos = 0;
    return r;
}

Reply chunks(std::vector<std::string> v) {
    Reply r;
    r.type = Reply::Type::Array;
    for (std::string& s : v) r.items.push_back(fake_redis::bulk(s));
    return r;
}

// catalog:index: in two chunks, a line Arcturus's tree could not have, and one that does not parse.
const std::vector<std::string> INDEX = {
    "0\t1\t1\t1\t1\t0\t213\tfront_page\tFront Page\t\n"
    "0\t2\t1\t1\t1\t0\t263\tfurni\tFurni\t\n"
    "1\t27\t1\t1\t1\t0\t10\ticed\tIced\t5,6\n"
    "1\t30\t1\t0\t1\t0\t11\tdisabled\tDisabled\t\n"
    "1\t40\t0\t1\t1\t0\t12\thidden\tHidden\t\n"
    "2\t41\t1\t1\t1\t0\t13\tunder_hidden\tUnder\t\n",
    "1\t50\t1\t1\t7\t0\t14\tstaff\tStaff\t\n"
    "2\t51\t1\t1\t1\t0\t15\tstaff_child\tSC\t\n"
    "1\t60\t1\t1\t1\t1\t16\thc\tHC\t\n"
    "garbage\n"
    "0\t3\t1\t1\t1\t0\t1\tlast\tLast\t\n"
    "2\t99\t1\t1\t1\t0\t1\ttoo_deep\tTooDeep\t\n"};

std::string offer(const std::string& head, const std::string& products) { return head + "\t" + products; }
const std::string CHAIR = "30\t1\ts\t30\tchair_norja\tdefault\t0\t0";
// Page 27's offers, as load_catalog.py writes them: id, page, name, credits, points, points type, amount, limited stack, club only,
// bulk, allow gift, offer id, extradata, then 8 fields a product.
const std::string O_CHAIR = offer("22\t27\tA1 TUN\t2\t0\t0\t1\t0\t0\t1\t1\t-1\t", CHAIR);
const std::string O_LIMITED = offer("23\t27\tltd_chair\t10\t0\t0\t1\t5\t0\t0\t1\t-1\t", CHAIR);
const std::string O_BADGE = offer("24\t27\tbadge_offer\t0\t0\t0\t1\t0\t0\t0\t0\t-1\t", "8\t1\tb\t0\tADM\tdefault\t0\t0");
const std::string O_WALLPAPER = offer("25\t27\twallpaper_single_101\t3\t0\t0\t1\t0\t0\t1\t0\t-1\t", "3000\t1\tI\t3000\twallpaper\tdefault\t0\t0");
const std::string O_BUNDLE = offer("26\t27\tbundle\t5\t0\t0\t1\t0\t0\t0\t0\t-1\t", CHAIR + "\t1\t3\ti\t1\tpost.it\tpostit\t0\t0");
const std::string O_DOOR = offer("27\t27\tdoor\t1\t0\t0\t1\t0\t0\t0\t1\t-1\t", "202\t1\ts\t202\tdoor\tteleport\t0\t0");
const std::string O_EFFECT = offer("28\t27\teffect\t0\t5\t0\t1\t0\t0\t0\t0\t-1\t", "7\t1\te\t7\tavatar_effect158\tdefault\t158\t159");
const std::string O_BOT = offer("29\t27\tbot_generic\t25\t0\t0\t1\t0\t0\t0\t0\t-1\tfigure:hd-180-1;name:Bob", "4\t1\tr\t4\tbot_generic\tdefault\t0\t0");
const std::string O_CLUB = offer("31\t27\thc_chair\t2\t0\t0\t1\t0\t1\t1\t1\t-1\t", CHAIR);
const std::string O_DUCKETS = offer("32\t27\tdragon\t0\t3600\t5\t1\t0\t0\t1\t1\t-1\t", "1627\t1\ts\t1627\trare_dragonlamp*1\tdefault\t0\t0");
const std::string O_TROPHY = offer("33\t27\ttrophy\t1\t0\t0\t1\t0\t0\t0\t1\t7\t", "60\t1\ts\t60\ttrophy_bronze\ttrophy\t0\t0");
const std::vector<std::string> PAGE_27 = {O_CHAIR, O_LIMITED, O_BADGE, O_WALLPAPER, O_BUNDLE, O_DOOR, O_EFFECT, O_BOT, O_CLUB,
                                          O_DUCKETS, O_TROPHY};

void parse_lines() {
    using hotel::catalog::java_split;
    CHECK(java_split("", ";") == std::vector<std::string_view>{""});
    CHECK(java_split("a;;", ";") == std::vector<std::string_view>{"a"});
    CHECK(java_split("||", "||").empty());
    CHECK(java_split("a||b||", "||") == (std::vector<std::string_view>{"a", "b"}));
    CHECK(java_split(";b", ";") == (std::vector<std::string_view>{"", "b"}));

    const auto e = hotel::catalog::IndexEntry::parse("1\t27\t1\t0\t3\t1\t10\ticed\tIced Line\t5,6");
    CHECK(e && e->depth == 1 && e->id == 27 && e->visible && !e->enabled && e->min_rank == 3 && e->club_only && e->icon_image == 10);
    CHECK(e && e->caption_save == "iced" && e->caption == "Iced Line" && e->offer_ids == "5,6");
    CHECK(!hotel::catalog::IndexEntry::parse("1\t27\t1\t0\t3\t1\t10\ticed\tIced"));            // a field short
    CHECK(!hotel::catalog::IndexEntry::parse("1\t27\t1\t0\t3\t1\t10\ticed\tIced\t\textra"));   // one too many
    CHECK(!hotel::catalog::IndexEntry::parse("1\t27\t2\t0\t3\t1\t10\ticed\tIced\t"));          // a flag that is not 0 or 1
    CHECK(!hotel::catalog::IndexEntry::parse("1\t2x\t1\t0\t3\t1\t10\ticed\tIced\t"));

    const auto o = Offer::parse(O_BUNDLE);
    CHECK(o && o->id == 26 && o->page_id == 27 && o->name == "bundle" && o->credits == 5 && !o->bulk && o->products.size() == 2);
    if (o && o->products.size() == 2) {
        CHECK(o->products[0].definition_id == 30 && o->products[0].amount == 1 && o->products[0].type == 's');
        CHECK(o->products[1].definition_id == 1 && o->products[1].amount == 3 && o->products[1].type == 'i');
        CHECK(o->products[1].name == "post.it" && o->products[1].interaction == "postit");
    }
    const auto w = Offer::parse(O_WALLPAPER);
    CHECK(w && w->products.size() == 1 && w->products[0].type == 'i');  // "I": the client is sent it lower case
    const auto odd = Offer::parse(offer("1\t1\tx\t1\t0\t0\t1\t0\t0\t0\t0\t-1\t", "5\t1\t2\t5\tn\tdefault\t0\t0"));
    CHECK(odd && odd->products[0].type == 's');  // FurnitureType.fromString: not a type letter, a floor item
    const auto none = Offer::parse("1\t1\tx\t1\t0\t0\t1\t0\t0\t0\t0\t-1\textra");
    CHECK(none && none->products.empty() && none->extradata == "extra");
    CHECK(!Offer::parse(offer("22\t27\tA1\t2\t0\t0\t1\t0\t0\t1\t1\t-1\t", "30\t1\ts\t30\tchair_norja\tdefault\t0")));  // cut short
    CHECK(!Offer::parse("22\t27\tA1\t2\t0\t0\t1\t0\t0\t1\t1"));
    CHECK(!Offer::parse(offer("22\t27\tA1\ttwo\t0\t0\t1\t0\t0\t1\t1\t-1\t", CHAIR)));

    const std::string value = "7\tdefault_3x3\t" + O_CHAIR;
    const auto p = hotel::catalog::PurchaseEntry::parse(value);
    CHECK(p && p->page_min_rank == 7 && p->page_layout == "default_3x3" && p->offer.id == 22 && p->offer.products.size() == 1);
    CHECK(!hotel::catalog::PurchaseEntry::parse("7\tdefault_3x3"));
    CHECK(!hotel::catalog::PurchaseEntry::parse("x\tdefault_3x3\t" + O_CHAIR));

    const auto f = hotel::catalog::Featured::parse("1\tThe Pet Shop\tpets.png\t0\tpet_animals\t-1");
    CHECK(f && f->slot == 1 && f->caption == "The Pet Shop" && f->type == 0 && f->value == "pet_animals" && f->expire == -1);
    CHECK(!hotel::catalog::Featured::parse("1\tThe Pet Shop\tpets.png\t3\tpet_animals\t-1"));
}

std::vector<std::pair<int32_t, int32_t>> seen(const IndexView& v) {
    std::vector<std::pair<int32_t, int32_t>> out;
    v.for_each([&](const hotel::catalog::IndexEntry& e, int32_t children) { out.emplace_back(e.id, children); });
    return out;
}

void index_filter() {
    const Reply index = chunks(INDEX);
    const IndexView member{index, 1, false};
    // Hidden: 40 (not visible) and 41 under it, 50 (rank 7) and 51 under it, 60 (club), the garbage, and 99 (deeper than it can be).
    CHECK(member.top() == 3);
    CHECK(seen(member) == (std::vector<std::pair<int32_t, int32_t>>{{1, 0}, {2, 2}, {27, 0}, {30, 0}, {3, 0}}));
    const IndexView staff{index, 7, true};
    CHECK(staff.top() == 3);
    CHECK(seen(staff) == (std::vector<std::pair<int32_t, int32_t>>{{1, 0}, {2, 4}, {27, 0}, {30, 0}, {50, 1}, {51, 0}, {60, 0}, {3, 0}}));
    const IndexView nothing{Reply{}, 7, true};
    CHECK(nothing.top() == 0 && nothing.size() == 0);
}

std::vector<std::string> strings_of(BodyReader& r, int32_t n) {
    std::vector<std::string> out;
    for (int32_t i = 0; i < n && r.ok; i++) out.push_back(r.str());
    return out;
}

void layouts() {
    hotel::catalog::Page p;
    p.header = "h", p.teaser = "t1;t2", p.special = "s", p.text1 = "one||two", p.text2 = "2", p.details = "d", p.text_teaser = "tt";
    auto layout = [&p](const char* name) {
        p.layout = name;
        return written([&](hotel::Writer& w) { hotel::catalog::write_layout(w, p); });
    };
    {
        const auto b = layout("default_3x3");
        BodyReader r = from_start(b);
        CHECK(r.str() == "default_3x3" && r.i32() == 3 && strings_of(r, 3) == (std::vector<std::string>{"h", "t1;t2", "s"}));
        CHECK(r.i32() == 3 && strings_of(r, 3) == (std::vector<std::string>{"one||two", "d", "tt"}) && r.at_end());
    }
    {
        const auto b = layout("frontpage");
        BodyReader r = from_start(b);
        CHECK(r.str() == "frontpage4" && r.i32() == 2 && strings_of(r, 2) == (std::vector<std::string>{"h", "t1;t2"}));
        CHECK(r.i32() == 3 && strings_of(r, 3) == (std::vector<std::string>{"one||two", "2", "tt"}) && r.at_end());
    }
    {
        const auto b = layout("frontpage_featured");  // the teaser and special images split at ';'
        BodyReader r = from_start(b);
        CHECK(r.str() == "frontpage_featured" && r.i32() == 4 && strings_of(r, 4) == (std::vector<std::string>{"h", "t1", "t2", "s"}));
        CHECK(r.i32() == 3 && strings_of(r, 3) == (std::vector<std::string>{"one||two", "d", "tt"}) && r.at_end());
    }
    {
        const auto b = layout("info_rentables");  // text1 split at "||"
        BodyReader r = from_start(b);
        CHECK(r.str() == "info_rentables" && r.i32() == 1 && r.str() == "h" && r.i32() == 2);
        CHECK(strings_of(r, 2) == (std::vector<std::string>{"one", "two"}) && r.i32() == 0 && r.at_end());
    }
    {
        const auto b = layout("recycler");
        BodyReader r = from_start(b);
        CHECK(r.str() == "recycler" && r.i32() == 2 && strings_of(r, 2).size() == 2 && r.i32() == 1 && r.str() == "one||two");
        CHECK(r.i32() == -1 && !r.boolean() && r.at_end());
    }
    {
        const auto b = layout("single_bundle");
        BodyReader r = from_start(b);
        CHECK(r.str() == "single_bundle" && r.i32() == 3 && strings_of(r, 3) == (std::vector<std::string>{"h", "t1;t2", ""}));
        CHECK(r.i32() == 4 && strings_of(r, 4) == (std::vector<std::string>{"one||two", "d", "tt", "2"}) && r.at_end());
    }
    {
        const auto b = layout("recycler_info");  // Arcturus's switch falls through: a RecyclerPrizesLayout
        BodyReader r = from_start(b);
        CHECK(r.str() == "recycler_prizes");
    }
    {
        const auto b = layout("marketplace");
        BodyReader r = from_start(b);
        CHECK(r.str() == "marketplace" && r.i32() == 0 && r.i32() == 0 && r.at_end());
    }
    {
        const auto b = layout("nonsense");
        BodyReader r = from_start(b);
        CHECK(r.str() == "default_3x3");
    }
}

struct ReadOffer {
    int32_t id = 0;
    std::string name;
    int32_t credits = 0, points = 0, points_type = 0;
    bool gift = false;
    struct Product {
        std::string type, param;
        int32_t sprite = 0, amount = 0, stack = 0, left = 0;
        bool limited = false;
    };
    std::vector<Product> products;
    int32_t club = 0;
    bool bulk = false;
    std::string image;
};

// An offer as Nitro's CatalogPageMessageOfferData reads it.
// on_page: the form a catalog page has; PurchaseOK's stops before its [bool][str image].
ReadOffer read_offer(BodyReader& r, bool on_page = true) {
    ReadOffer o;
    o.id = r.i32();
    o.name = r.str();
    CHECK(!r.boolean());
    o.credits = r.i32(), o.points = r.i32(), o.points_type = r.i32();
    o.gift = r.boolean();
    const int32_t n = r.i32();
    for (int32_t i = 0; i < n && r.ok; i++) {
        ReadOffer::Product p;
        p.type = r.str();
        if (p.type == "b") {
            p.param = r.str();
        } else {
            p.sprite = r.i32();
            p.param = r.str();
            p.amount = r.i32();
            p.limited = r.boolean();
            if (p.limited) p.stack = r.i32(), p.left = r.i32();
        }
        o.products.push_back(p);
    }
    o.club = r.i32();
    o.bulk = r.boolean();
    if (!on_page) return o;  // PurchaseOK ends here, where Nitro stops reading
    CHECK(!r.boolean());
    o.image = r.str();
    return o;
}

ReadOffer offer_written(const std::string& line, int32_t sold = 0) {
    const auto o = Offer::parse(line);
    CHECK(o.has_value());
    if (!o) return {};
    const auto b = written([&](hotel::Writer& w) { hotel::catalog::write_offer(w, *o, sold); });
    BodyReader r = from_start(b);
    ReadOffer x = read_offer(r);
    CHECK(r.at_end());
    return x;
}

void offers() {
    const ReadOffer chair = offer_written(O_CHAIR);
    CHECK(chair.id == 22 && chair.name == "A1 TUN" && chair.credits == 2 && chair.gift && chair.bulk && chair.image == "A1 TUN.png");
    CHECK(chair.products.size() == 1 && chair.products[0].type == "s" && chair.products[0].sprite == 30 && chair.products[0].param.empty());
    CHECK(chair.products[0].amount == 1 && !chair.products[0].limited && chair.club == 0);
    const ReadOffer ltd = offer_written(O_LIMITED, 2);
    CHECK(ltd.products.size() == 1 && ltd.products[0].limited && ltd.products[0].stack == 5 && ltd.products[0].left == 3);
    const ReadOffer badge = offer_written(O_BADGE);  // a badge: its code, and nothing else
    CHECK(badge.products.size() == 1 && badge.products[0].type == "b" && badge.products[0].param == "ADM");
    const ReadOffer wall = offer_written(O_WALLPAPER);  // wallpaper_single_101: the third part of the name
    CHECK(wall.products.size() == 1 && wall.products[0].type == "i" && wall.products[0].param == "101");
    const ReadOffer bot = offer_written(O_BOT);  // a bot: the figure from the extradata
    CHECK(bot.products.size() == 1 && bot.products[0].type == "r" && bot.products[0].param == "hd-180-1");
    const ReadOffer club = offer_written(O_CLUB);
    CHECK(club.club == 1);
    const ReadOffer bundle = offer_written(O_BUNDLE);
    CHECK(bundle.products.size() == 2 && bundle.products[1].amount == 3 && !bundle.bulk);
    const ReadOffer duckets = offer_written(O_DUCKETS);
    CHECK(duckets.points == 3600 && duckets.points_type == 5);
}

void discount() {
    using hotel::discounted_price;
    CHECK(discounted_price(3, 1, true) == 3);
    CHECK(discounted_price(3, 5, true) == 15);
    CHECK(discounted_price(3, 6, true) == 15);    // 1 of 6 free
    CHECK(discounted_price(3, 11, true) == 27);   // and one more at 11: a batch less one
    CHECK(discounted_price(3, 12, true) == 27);
    CHECK(discounted_price(3, 40, true) == 84);   // 6 batches, 5 bonus, 1 at 40
    CHECK(discounted_price(3, 100, true) == 201); // 16 batches, 15 bonus, 2 at 40 and 99
    CHECK(discounted_price(3, 6, false) == 18);
    CHECK(discounted_price(INT32_MAX, 100, false) == int64_t(INT32_MAX) * 100);  // no int overflow, as Arcturus would have
}

// ---- through the hotel ----

void load_catalog() {
    fake_redis::lists = {{"catalog:index", INDEX}, {"catalog:offers:27", {}}, {"catalog:offers:1", {}}};
    for (const std::string& o : PAGE_27) fake_redis::lists["catalog:offers:27"].push_back(o + "\n");
    fake_redis::hashes["catalog:page:27"] = {{"layout", "default_3x3"}, {"min_rank", "1"}, {"visible", "1"}, {"enabled", "1"},
                                            {"club_only", "0"}, {"header", "iced_header"}, {"teaser", ""}, {"special", ""},
                                            {"text1", "Iced"}, {"text2", ""}, {"details", ""}, {"text_teaser", ""}};
    fake_redis::hashes["catalog:page:1"] = fake_redis::with(fake_redis::hashes["catalog:page:27"], "layout", "frontpage");
    fake_redis::hashes["catalog:page:30"] = fake_redis::with(fake_redis::hashes["catalog:page:27"], "enabled", "0");
    fake_redis::hashes["catalog:page:50"] = fake_redis::with(fake_redis::hashes["catalog:page:27"], "min_rank", "7");
    fake_redis::strings["catalog:featured"] = "1\tThe Pet Shop\tpets.png\t0\tpet_animals\t-1\n2\tPage\tp.png\t1\t27\t100\n";
    fake_redis::hashes["catalog:sold"] = {{"23", "2"}};
    auto& purchases = fake_redis::hashes["catalog:offer"];
    for (const std::string& o : PAGE_27) purchases["27:" + std::string(o.substr(0, o.find('\t')))] = "1\tdefault_3x3\t" + o;
    purchases["-1:33"] = "1\tdefault_3x3\t" + O_TROPHY;
    purchases["50:22"] = "7\tdefault_3x3\t" + O_CHAIR;
    purchases["9:29"] = "1\tbots\t" + O_BOT;
}

std::vector<const fake::Sent*> sent_to(int conn, uint16_t header) {
    std::vector<const fake::Sent*> out;
    for (const fake::Sent& s : fake::sent)
        if (s.conn == conn && header_of(s) == header) out.push_back(&s);
    return out;
}

hotel::User* logged_in(int conn, const char* name) {
    CHECK(login(conn, token_for(name)));
    fake_redis::answer_all(false);  // what logging in asked
    fake::sent.clear();
    return g_hotel.users.find_by_username(name);
}

void index_through_the_hotel() {
    begin();
    load_catalog();
    hotel::User* u = logged_in(1, "Carol");
    if (!u) return;
    CHECK(hotel::on_message(g_hotel, 1, packet_with(hotel::packets::in::REQUEST_CATALOG_MODE, str_body("NORMAL"))));
    fake::run_posted();
    CHECK(headers_sent_to(1) == std::vector<uint16_t>{out::CATALOG_MODE});  // at once; the pages once Redis answers
    CHECK(fake_redis::queries.size() == 1);
    if (!fake_redis::queries.empty())  // no more chunks than a packet can hold: 48 KB, 7 of 8000 bytes
        CHECK(fake_redis::queries.front().commands[0] == (core::redis::Command{"LRANGE", "catalog:index", "0", "6"}));
    fake_redis::answer();
    const auto lists = sent_to(1, out::CATALOG_PAGES_LIST);
    CHECK(lists.size() == 1);
    if (lists.size() == 1) {
        BodyReader r{lists[0]->bytes};
        CHECK(r.boolean() && r.i32() == 0 && r.i32() == -1 && r.str() == "root" && r.str().empty() && r.i32() == 0 && r.i32() == 3);
        // Front Page, then Furni with its two children, Iced (and its two offer ids) and Disabled (sent with id -1), then Last.
        CHECK(r.boolean() && r.i32() == 213 && r.i32() == 1 && r.str() == "front_page" && r.str() == "Front Page" && r.i32() == 0);
        CHECK(r.i32() == 0);
        CHECK(r.boolean() && r.i32() == 263 && r.i32() == 2 && r.str() == "furni" && r.str() == "Furni" && r.i32() == 0 && r.i32() == 2);
        CHECK(r.boolean() && r.i32() == 10 && r.i32() == 27 && r.str() == "iced" && r.str() == "Iced");
        CHECK(r.i32() == 2 && r.i32() == 5 && r.i32() == 6 && r.i32() == 0);
        CHECK(r.boolean() && r.i32() == 11 && r.i32() == -1 && r.str() == "disabled" && r.str() == "Disabled" && r.i32() == 0 && r.i32() == 0);
        CHECK(r.boolean() && r.i32() == 1 && r.i32() == 3 && r.str() == "last" && r.str() == "Last" && r.i32() == 0 && r.i32() == 0);
        CHECK(!r.boolean() && r.str() == "NORMAL" && r.at_end());
    }

    // Staff: every page, with its id after its caption.
    u->set_rank(*hotel::find_rank(7));
    fake::sent.clear();
    CHECK(hotel::on_message(g_hotel, 1, packet_with(hotel::packets::in::REQUEST_CATALOG_MODE, str_body("BUILDERS_CLUB"))));
    fake_redis::answer();
    const auto modes = sent_to(1, out::CATALOG_MODE);
    CHECK(modes.size() == 1 && BodyReader{modes[0]->bytes}.i32() == 1);
    const auto staff = sent_to(1, out::CATALOG_PAGES_LIST);
    CHECK(staff.size() == 1);
    if (staff.size() == 1) {
        BodyReader r{staff[0]->bytes};
        r.boolean(), r.i32(), r.i32(), r.str(), r.str(), r.i32();
        CHECK(r.i32() == 3 && r.boolean() && r.i32() == 213 && r.i32() == 1 && r.str() == "front_page" && r.str() == "Front Page (1)");
    }

    // Redis down: an index with nothing in it.
    fake::sent.clear();
    CHECK(hotel::on_message(g_hotel, 1, packet_with(hotel::packets::in::REQUEST_CATALOG_MODE, str_body("NORMAL"))));
    fake_redis::answer(false);
    const auto empty = sent_to(1, out::CATALOG_PAGES_LIST);
    CHECK(empty.size() == 1);
    if (empty.size() == 1) {
        BodyReader r{empty[0]->bytes};
        r.boolean(), r.i32(), r.i32(), r.str(), r.str(), r.i32();
        CHECK(r.i32() == 0 && !r.boolean() && r.str() == "NORMAL" && r.at_end());
    }
    end({1});
}

std::vector<uint8_t> page_request(int32_t page, int32_t offer_id = -1) {
    std::vector<uint8_t> b;
    put_i32(b, page);
    put_i32(b, offer_id);
    put_str(b, "NORMAL");
    return packet_with(hotel::packets::in::REQUEST_CATALOG_PAGE, b);
}

void pages_through_the_hotel() {
    begin();
    load_catalog();
    hotel::User* u = logged_in(2, "Dave");
    if (!u) return;

    // Page 27 has a limited edition: its sales are asked for, then the page sent.
    CHECK(hotel::on_message(g_hotel, 2, page_request(27, 22)));
    fake_redis::answer();
    CHECK(fake_redis::queries.size() == 1 && sent_to(2, out::CATALOG_PAGE).empty());
    if (!fake_redis::queries.empty())
        CHECK(fake_redis::queries.front().commands[0] == (core::redis::Command{"HMGET", "catalog:sold", "23"}));
    fake_redis::answer();
    auto page = sent_to(2, out::CATALOG_PAGE);
    CHECK(page.size() == 1);
    if (page.size() == 1) {
        BodyReader r{page[0]->bytes};
        CHECK(r.i32() == 27 && r.str() == "NORMAL" && r.str() == "default_3x3" && r.i32() == 3 && r.str() == "iced_header");
        strings_of(r, 2);
        CHECK(r.i32() == 3 && r.str() == "Iced");
        strings_of(r, 2);
        CHECK(r.i32() == int32_t(PAGE_27.size()));
        std::vector<ReadOffer> offers;
        for (size_t i = 0; i < PAGE_27.size(); i++) offers.push_back(read_offer(r));
        CHECK(offers[0].id == 22 && offers[1].id == 23 && offers[1].products[0].left == 3);  // 2 of 5 sold
        CHECK(r.i32() == 22 && !r.boolean() && r.at_end());  // the offer asked for; no featured slots on this layout
    }

    // The front page: its featured slots after the offers.
    fake::sent.clear();
    CHECK(hotel::on_message(g_hotel, 2, page_request(1)));
    fake_redis::answer();
    page = sent_to(2, out::CATALOG_PAGE);
    CHECK(page.size() == 1);
    if (page.size() == 1) {
        BodyReader r{page[0]->bytes};
        CHECK(r.i32() == 1 && r.str() == "NORMAL" && r.str() == "frontpage4");
        r.i32(), strings_of(r, 2), r.i32(), strings_of(r, 3);
        CHECK(r.i32() == 0 && r.i32() == -1 && !r.boolean() && r.i32() == 2);
        CHECK(r.i32() == 1 && r.str() == "The Pet Shop" && r.str() == "pets.png" && r.i32() == 0 && r.str() == "pet_animals");
        r.i32();  // now less the expiry
        CHECK(r.i32() == 2 && r.str() == "Page" && r.str() == "p.png" && r.i32() == 1 && r.i32() == 27);
        r.i32();
        CHECK(r.at_end());
    }

    // Nothing for a disabled page, a page above the user's rank, one that is not there, or page 0 (no Redis at all).
    fake::sent.clear();
    for (int32_t id : {30, 50, 77}) {
        CHECK(hotel::on_message(g_hotel, 2, page_request(id)));
        fake_redis::answer_all();
    }
    CHECK(hotel::on_message(g_hotel, 2, page_request(0)));
    CHECK(fake_redis::queries.empty() && sent_to(2, out::CATALOG_PAGE).empty());
    end({2});
}

std::vector<uint8_t> buy_request(int32_t page, int32_t offer_id, std::string_view extradata = "", int32_t count = 1) {
    std::vector<uint8_t> b;
    put_i32(b, page);
    put_i32(b, offer_id);
    put_str(b, extradata);
    put_i32(b, count);
    return packet_with(hotel::packets::in::CATALOG_BUY_ITEM, b);
}

// Buys, past the cooldown, and answers Redis.
void buy(int conn, int32_t page, int32_t offer_id, std::string_view extradata = "", int32_t count = 1) {
    fake::now_us += 2 * core::US_PER_S;
    fake::sent.clear();
    CHECK(hotel::on_message(g_hotel, conn, buy_request(page, offer_id, extradata, count)));
    fake_redis::answer_all();
}

int32_t failed_with(int conn) {
    const auto f = sent_to(conn, out::ALERT_PURCHASE_FAILED);
    return f.size() == 1 ? BodyReader{f[0]->bytes}.i32() : -1;
}

int32_t unavailable_with(int conn) {
    const auto f = sent_to(conn, out::ALERT_PURCHASE_UNAVAILABLE);
    return f.size() == 1 ? BodyReader{f[0]->bytes}.i32() : -1;
}

const std::vector<uint16_t> BOUGHT = {out::USER_CREDITS, out::ADD_HABBO_ITEM, out::PURCHASE_OK, out::INVENTORY_REFRESH};

void buying() {
    begin();
    load_catalog();
    hotel::User* u = logged_in(3, "Erin");
    if (!u) return;
    u->set_credits(100);
    auto& items = u->inventory.items;

    fake::now_us = (fake::now_us / core::US_PER_S + 1) * core::US_PER_S;  // so the purchase is at the start of a second
    buy(3, 27, 22);  // a chair, 2 credits
    CHECK(headers_sent_to(3) == BOUGHT && u->credits() == 98 && items.size() == 1 && items.items()[0].definition_id == 30);
    if (const auto ok = sent_to(3, out::PURCHASE_OK); ok.size() == 1) {
        BodyReader r{ok[0]->bytes};
        CHECK(read_offer(r, false).id == 22 && r.at_end());
    }

    // Again within a quarter of a second: dropped unanswered (Arcturus's CatalogBuyItemEvent.getRatelimit). Within the purchase
    // cooldown, past that: refused.
    fake::sent.clear();
    fake::now_us += 100'000;
    CHECK(hotel::on_message(g_hotel, 3, buy_request(27, 22)));
    fake::run_posted();
    CHECK(fake_redis::queries.empty() && fake::sent.empty());
    fake::now_us += 200'000;
    CHECK(hotel::on_message(g_hotel, 3, buy_request(27, 22)));
    fake::run_posted();
    CHECK(fake_redis::queries.empty() && failed_with(3) == hotel::AlertPurchaseFailedComposer::SERVER_ERROR);

    buy(3, 27, 22, "", 6);  // six at once: one free
    CHECK(headers_sent_to(3) == BOUGHT && u->credits() == 88 && items.size() == 7);
    buy(3, 27, 26, "", 6);  // a bundle cannot be bought many at once
    CHECK(unavailable_with(3) == hotel::AlertPurchaseUnavailableComposer::ILLEGAL && items.size() == 7);
    buy(3, 27, 22, "", 0);
    CHECK(unavailable_with(3) == hotel::AlertPurchaseUnavailableComposer::ILLEGAL);
    buy(3, 27, 22, "", 101);  // more than 100
    CHECK(unavailable_with(3) == hotel::AlertPurchaseUnavailableComposer::ILLEGAL && !sent_to(3, out::GENERIC_ALERT).empty());

    buy(3, 27, 26);  // the bundle: a chair and three post-its
    CHECK(headers_sent_to(3) == BOUGHT && u->credits() == 83 && items.size() == 11);
    buy(3, 27, 27);  // a teleport: a pair
    CHECK(headers_sent_to(3) == BOUGHT && items.size() == 13);
    buy(3, 27, 33, "Well done");  // a trophy: inscribed
    CHECK(headers_sent_to(3) == BOUGHT && items.size() == 14);
    if (items.size() == 14) CHECK(items.items()[13].extradata.starts_with("Erin\t") && items.items()[13].extradata.ends_with("\tWell done"));
    // Furniture is in the offer's state, whatever the client sends: written as it asked, it could be a gift's contents.
    buy(3, 27, 22, R"({"items":[{"id":999,"definition":31}]})");
    CHECK(headers_sent_to(3) == BOUGHT && items.size() == 15);
    if (items.size() == 15) CHECK(items.items()[14].extradata == "0");
    if (items.size() == 15) items.remove(items.items()[14].id);  // as it was, for what follows
    u->set_credits(u->credits() + 2);

    buy(3, 27, 31);  // club only
    CHECK(unavailable_with(3) == hotel::AlertPurchaseUnavailableComposer::REQUIRES_CLUB);
    u->inventory.club.add(86400, core::now_us() / core::US_PER_S);
    buy(3, 27, 31);
    CHECK(headers_sent_to(3) == BOUGHT && items.size() == 15);

    buy(3, 27, 29);  // a bot: the hotel has none to give
    CHECK(failed_with(3) == hotel::AlertPurchaseFailedComposer::SERVER_ERROR && items.size() == 15);
    buy(3, 9, 29);  // nor from the bots page
    CHECK(failed_with(3) == hotel::AlertPurchaseFailedComposer::SERVER_ERROR);
    buy(3, 27, 99);  // not on that page
    CHECK(failed_with(3) == hotel::AlertPurchaseFailedComposer::SERVER_ERROR);
    buy(3, 50, 22);  // a page above the user's rank
    CHECK(unavailable_with(3) == hotel::AlertPurchaseUnavailableComposer::ILLEGAL);
    buy(3, -1, 33);  // by its offer id, from no page in particular
    CHECK(headers_sent_to(3) == BOUGHT && items.size() == 16);

    // Duckets (points type 5) and an effect (points type 0).
    buy(3, 27, 32);  // cannot pay: nothing at all is sent, as Arcturus
    CHECK(fake::sent.empty() && items.size() == 16);
    u->set_currency(5, 4000);
    u->set_currency(0, 10);
    buy(3, 27, 32);
    CHECK(headers_sent_to(3) == (std::vector<uint16_t>{out::USER_POINTS, out::ADD_HABBO_ITEM, out::PURCHASE_OK, out::INVENTORY_REFRESH}));
    CHECK(u->currency(5) == 400 && items.size() == 17);
    buy(3, 27, 28);
    CHECK(u->currency(0) == 5 && u->inventory.effects.find(158) && items.size() == 17);

    // A badge, once.
    buy(3, 27, 24);
    CHECK(u->inventory.badges.find("ADM") && !sent_to(3, out::ADD_USER_BADGE).empty());
    buy(3, 27, 24);
    CHECK(failed_with(3) == hotel::AlertPurchaseFailedComposer::ALREADY_HAVE_BADGE);

    // Redis down.
    fake::now_us += 2 * core::US_PER_S;
    fake::sent.clear();
    CHECK(hotel::on_message(g_hotel, 3, buy_request(27, 22)));
    fake_redis::answer(false);
    CHECK(failed_with(3) == hotel::AlertPurchaseFailedComposer::SERVER_ERROR);

    // Staff pay nothing.
    u->set_rank(*hotel::find_rank(7));
    const int32_t credits = u->credits();
    buy(3, 27, 22);
    CHECK(sent_to(3, out::PURCHASE_OK).size() == 1 && u->credits() == credits && sent_to(3, out::USER_CREDITS).empty());
    end({3});
}

void limited_editions() {
    begin();
    load_catalog();
    hotel::User* u = logged_in(4, "Finn");
    if (!u) return;
    u->set_credits(100);
    int64_t next = 3;
    std::vector<core::redis::Command> evals;
    fake_redis::other = [&](const core::redis::Command& c) {
        evals.push_back(c);
        return fake_redis::integer(next);
    };

    buy(4, 27, 23);
    CHECK(evals.size() == 1 && headers_sent_to(4) == BOUGHT && u->credits() == 90);
    if (evals.size() == 1) CHECK(evals[0][0] == "EVAL" && evals[0][3] == "catalog:sold" && evals[0][5] == "23" && evals[0][6] == "5");
    const auto& items = u->inventory.items.items();
    CHECK(items.size() == 1 && items[0].limited_number == 3 && items[0].limited_stack == 5);
    if (const auto ok = sent_to(4, out::PURCHASE_OK); ok.size() == 1) {
        BodyReader r{ok[0]->bytes};
        CHECK(read_offer(r, false).products[0].left == 2);
    }
    buy(4, 27, 23, "", 4);  // one at a time, whatever was asked
    CHECK(u->inventory.items.size() == 2 && u->credits() == 80);

    next = 0;  // sold out: nothing paid
    buy(4, 27, 23);
    CHECK(headers_sent_to(4) == std::vector<uint16_t>{out::ALERT_LIMITED_SOLD_OUT} && u->credits() == 80);

    // Three a day of one offer.
    next = 4;
    buy(4, 27, 23);
    CHECK(u->inventory.items.size() == 3);
    buy(4, 27, 23);
    CHECK(headers_sent_to(4) == std::vector<uint16_t>{out::GENERIC_ALERT} && u->inventory.items.size() == 3);
    fake::now_us += 86400 * core::US_PER_S;
    buy(4, 27, 23);
    CHECK(u->inventory.items.size() == 4);

    // Redis gives nonsense: nothing sold.
    fake_redis::other = [](const core::redis::Command&) { return fake_redis::bulk("x"); };
    buy(4, 27, 23);
    CHECK(failed_with(4) == hotel::AlertPurchaseFailedComposer::SERVER_ERROR && u->inventory.items.size() == 4);
    fake_redis::other = nullptr;
    end({4});
}

void full_inventory() {
    begin();
    load_catalog();
    hotel::User* u = logged_in(5, "Gale");
    if (!u) return;
    u->set_credits(1000000);
    while (u->inventory.items.size() + 1 < core::MAX_INVENTORY_ITEMS) u->inventory.items.add(30);
    buy(5, 27, 27);  // a teleport pair does not fit in the one place left
    CHECK(failed_with(5) == hotel::AlertPurchaseFailedComposer::SERVER_ERROR && !sent_to(5, out::GENERIC_ALERT).empty());
    buy(5, 27, 22);
    CHECK(u->inventory.items.full());
    fake::now_us += 2 * core::US_PER_S;
    fake::sent.clear();
    CHECK(hotel::on_message(g_hotel, 5, buy_request(27, 22)));  // full: refused before Redis
    fake::run_posted();
    CHECK(fake_redis::queries.empty() && failed_with(5) == hotel::AlertPurchaseFailedComposer::SERVER_ERROR);
    end({5});
}

void gifts_and_discount() {
    begin();
    hotel::User* u = logged_in(6, "Hal");
    if (!u) return;
    fake_redis::hashes["catalog:gifts"] = {{"wrappers", "3372,3373"}, {"boxes", "187"}};
    CHECK(hotel::on_message(g_hotel, 6, request_packet(hotel::packets::in::REQUEST_GIFT_CONFIGURATION)));
    fake_redis::answer();
    const auto g = sent_to(6, out::GIFT_CONFIGURATION);
    CHECK(g.size() == 1);
    if (g.size() == 1) {
        BodyReader r{g[0]->bytes};
        CHECK(r.boolean() && r.i32() == 10 && r.i32() == 2 && r.i32() == 3372 && r.i32() == 3373 && r.i32() == 8);
        for (int i = 0; i < 8; i++) r.i32();
        CHECK(r.i32() == 11);
        for (int i = 0; i < 11; i++) r.i32();
        CHECK(r.i32() == 1 && r.i32() == 187 && r.at_end());
    }
    CHECK(hotel::on_message(g_hotel, 6, request_packet(hotel::packets::in::REQUEST_DISCOUNT)));
    fake::run_posted();
    const auto d = sent_to(6, out::DISCOUNT);
    CHECK(d.size() == 1);
    if (d.size() == 1) {
        BodyReader r{d[0]->bytes};
        CHECK(r.i32() == 100 && r.i32() == 6 && r.i32() == 1 && r.i32() == 1 && r.i32() == 2 && r.i32() == 40 && r.i32() == 99 && r.at_end());
    }
    end({6});
}

std::vector<uint8_t> select_club_gift(std::string_view name) {
    std::vector<uint8_t> b;
    put_str(b, name);
    return packet_with(hotel::packets::in::SELECT_CLUB_GIFT, b);
}

// The monthly club gift: a gift for each club month (31 days) begun, chosen from catalog:club_gifts.
void club_gifts() {
    begin();
    // Offers of the club_gift page: one for anyone, one after 62 days of club.
    const std::string gift = offer("40\t15\tchair_gift\t0\t0\t0\t1\t0\t0\t0\t0\t-1\t0", CHAIR);
    const std::string later = offer("41\t15\tlater_gift\t0\t0\t0\t1\t0\t0\t0\t0\t-1\t62", CHAIR);
    fake_redis::lists = {{"catalog:club_gifts", {gift + "\n" + later + "\n"}}};
    fake_redis::hashes["furni:30"] = fake_redis::chair_norja();
    hotel::User* u = logged_in(7, "Ivy");
    if (!u) return;
    const auto now = [] { return fake::now_us / core::US_PER_S; };

    // Without club, no gift: refused before Redis.
    CHECK(hotel::on_message(g_hotel, 7, select_club_gift("chair_gift")));
    fake::run_posted();
    CHECK(fake_redis::queries.empty() && failed_with(7) == hotel::AlertPurchaseFailedComposer::SERVER_ERROR);

    // Joining: no month begun yet, so no notice. 33 days on, two have.
    fake::sent.clear();
    hotel::add_club(g_hotel, *u, 40 * 86400, now());
    fake::run_posted();
    CHECK(sent_to(7, out::CLUB_GIFT_NOTIFICATION).empty());
    fake::now_us += 33LL * 86400 * core::US_PER_S;
    CHECK(u->inventory.club.gifts_left(now()) == 2);

    fake::sent.clear();
    CHECK(hotel::on_message(g_hotel, 7, request_packet(hotel::packets::in::GET_CLUB_GIFT_INFO)));
    fake_redis::answer_all();
    if (const auto info = sent_to(7, out::CLUB_GIFT_INFO); info.size() == 1) {
        BodyReader r{info[0]->bytes};
        CHECK(r.i32() == 29 && r.i32() == 2 && r.i32() == 2);  // days to the third month, gifts left, offers
        CHECK(read_offer(r).id == 40 && read_offer(r).id == 41 && r.i32() == 2);
        CHECK(r.i32() == 40 && !r.boolean() && r.i32() == 0 && r.boolean());
        CHECK(r.i32() == 41 && !r.boolean() && r.i32() == 62 && !r.boolean() && r.at_end());
    } else {
        CHECK(false);
    }

    // Not in the club long enough, no such offer, no name.
    for (const char* name : {"later_gift", "nothing", ""}) {
        fake::sent.clear();
        CHECK(hotel::on_message(g_hotel, 7, select_club_gift(name)));
        fake_redis::answer_all();
        fake::run_posted();
        CHECK(failed_with(7) == hotel::AlertPurchaseFailedComposer::SERVER_ERROR && u->inventory.items.size() == 0);
    }

    // Chosen, by a name in any case.
    fake::sent.clear();
    CHECK(hotel::on_message(g_hotel, 7, select_club_gift("CHAIR_GIFT")));
    fake_redis::answer_all();
    CHECK(headers_sent_to(7) == (std::vector<uint16_t>{out::ADD_HABBO_ITEM, out::CLUB_GIFT_RECEIVED}));
    CHECK(u->inventory.items.size() == 1 && u->inventory.items.items()[0].definition_id == 30 &&
          u->inventory.club.gifts_claimed() == 1 && u->inventory.club.gifts_left(now()) == 1);
    if (const auto got = sent_to(7, out::CLUB_GIFT_RECEIVED); got.size() == 1) {
        BodyReader r{got[0]->bytes};
        CHECK(r.str() == "CHAIR_GIFT" && r.i32() == 1 && r.str() == "s" && r.i32() == 30 && r.str().empty() && r.i32() == 1 &&
              !r.boolean() && r.at_end());
    }

    // Two at once, with one gift left: the second is refused once its definitions are there.
    fake::sent.clear();
    CHECK(hotel::on_message(g_hotel, 7, select_club_gift("chair_gift")));
    CHECK(hotel::on_message(g_hotel, 7, select_club_gift("chair_gift")));
    fake_redis::answer_all();
    CHECK(u->inventory.items.size() == 2 && u->inventory.club.gifts_left(now()) == 0 && sent_to(7, out::CLUB_GIFT_RECEIVED).size() == 1 &&
          failed_with(7) == hotel::AlertPurchaseFailedComposer::SERVER_ERROR);
    end({7});

    // Joining again after months of club before: told of the gifts waiting.
    begin();
    hotel::User* v = logged_in(8, "Jo");
    if (!v) return;
    v->inventory.club.restore({now() - 40 * 86400, 35 * 86400, false});
    hotel::add_club(g_hotel, *v, 86400, now());
    fake::run_posted();
    if (const auto n = sent_to(8, out::CLUB_GIFT_NOTIFICATION); n.size() == 1) {
        BodyReader r{n[0]->bytes};
        CHECK(r.i32() == 2 && r.at_end());
    } else {
        CHECK(false);
    }
    end({8});
}

}  // namespace

int main() {
    return run_tests({{"parse_lines", parse_lines},
                      {"index_filter", index_filter},
                      {"layouts", layouts},
                      {"offers", offers},
                      {"discount", discount},
                      {"index_through_the_hotel", index_through_the_hotel},
                      {"pages_through_the_hotel", pages_through_the_hotel},
                      {"buying", buying},
                      {"limited_editions", limited_editions},
                      {"full_inventory", full_inventory},
                      {"gifts_and_discount", gifts_and_discount},
                      {"club_gifts", club_gifts}});
}
