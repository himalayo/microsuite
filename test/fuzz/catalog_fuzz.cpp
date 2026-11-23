// The catalog's readers (hotel/catalog/catalog.hpp) on whatever Redis could hold: index lines, offer lines, pages and featured
// slots, as scripts/load_catalog.py would write them or not at all, and the packets written from them.
//
// Each operation: [op] then
//   op % 4 == 0  an index: [rank][club] then [uint8 n % 8] chunks, each [uint8 k] lines of [uint8 len][bytes], joined with '\n'
//   op % 4 == 1  an offer line [uint8 len][bytes], which is also read as catalog:offer's value; and [int32 sold]
//   op % 4 == 2  a page: [uint8 n % 16] hash fields, each [uint8 name % 14][uint8 len][value], then offers as an index's chunks,
//                featured lines [uint8 len][bytes], and [int32 offer id]
//   op % 4 == 3  a price: [int32 price][int32 count][bulk]
// Each line is made from the input's bytes with every byte 0xFF a tab, so that lines have fields. Checked: every packet measures
// what it writes; the index's counts add up (each page seen but the root's children is under exactly one); a product's type is one
// the client knows; a price is never negative, and never more than without the discount.
#include <cstdio>
#include <string>
#include <vector>

#include "fuzz.hpp"
#include "hotel/catalog/catalog.hpp"
#include "hotel/catalog/composers.hpp"
#include "hotel/catalog/purchase.hpp"

using core::resp::Reply;

namespace {

std::string line(fuzz::Input& in) {
    std::string s(in.bytes(in.u8()));
    for (char& c : s)
        if (uint8_t(c) == 0xFF) c = '\t';
    return s;
}

Reply bulk(std::string s) {
    Reply r;
    r.type = Reply::Type::Bulk;
    r.str = std::move(s);
    return r;
}

Reply chunks(fuzz::Input& in) {
    Reply r;
    r.type = Reply::Type::Array;
    const int n = in.u8() % 8;
    for (int i = 0; i < n; i++) {
        std::string chunk;
        const int k = in.u8();
        for (int j = 0; j < k && !in.empty(); j++) chunk += line(in) + "\n";
        r.items.push_back(bulk(std::move(chunk)));
    }
    return r;
}

// The composer measures what it writes, and writes it whole.
void check_written(const hotel::Composer& c) {
    hotel::Writer m = hotel::Writer::measuring();
    if (!c.compose(m)) return;  // a string over 64 KB: refused, not written
    std::vector<uint8_t> b(m.size());
    hotel::Writer w{b};
    if (!c.compose(w) || w.size() != b.size()) __builtin_trap();
}

void index(fuzz::Input& in) {
    const int32_t rank = in.u8() % 9;
    const bool club = in.u8() & 1;
    const Reply r = chunks(in);
    const hotel::catalog::IndexView v{r, rank, club};
    int64_t children = 0;
    size_t seen = 0;
    v.for_each([&](const hotel::catalog::IndexEntry& e, int32_t n) {
        if (e.depth < 0 || !e.visible || e.min_rank > rank || (e.club_only && !club)) __builtin_trap();
        children += n;
        seen++;
    });
    if (seen != v.size() || children + v.top() != int64_t(seen)) __builtin_trap();
    check_written(hotel::CatalogPagesListComposer{v, (rank & 1) != 0, "NORMAL"});
}

struct OfferComposer : hotel::Composer {
    const hotel::catalog::Offer& o;
    int32_t sold;
    OfferComposer(const hotel::catalog::Offer& offer, int32_t s) : Composer(0), o(offer), sold(s) {}
    void body(hotel::Writer& w) const override { hotel::catalog::write_offer(w, o, sold); }
};

void offer(fuzz::Input& in) {
    const std::string l = line(in);
    const int32_t sold = in.i32();
    if (const auto o = hotel::catalog::Offer::parse(l)) {
        for (const hotel::catalog::Product& p : o->products)
            if (std::string_view("siebrhp").find(p.type) == std::string_view::npos) __builtin_trap();
        check_written(OfferComposer{*o, sold});
        check_written(hotel::PurchaseOKComposer{*o, sold});
    }
    if (const auto e = hotel::catalog::PurchaseEntry::parse(l)) check_written(OfferComposer{e->offer, sold});
}

void page(fuzz::Input& in) {
    static constexpr const char* NAMES[] = {"layout", "min_rank", "visible", "enabled", "club_only", "header", "teaser",
                                            "special", "text1", "text2", "details", "text_teaser", "other", ""};
    static constexpr const char* LAYOUTS[] = {"default_3x3", "frontpage", "frontpage_featured", "info_rentables", "recycler",
                                              "single_bundle", "marketplace", "club_buy", "nonsense"};
    Reply hash;
    hash.type = Reply::Type::Array;
    const int n = in.u8() % 16;
    for (int i = 0; i < n; i++) {
        const uint8_t name = in.u8() % 14;
        std::string value = line(in);
        if (name == 0 && !value.empty()) value = LAYOUTS[uint8_t(value[0]) % std::size(LAYOUTS)];
        hash.items.push_back(bulk(NAMES[name]));
        hash.items.push_back(bulk(std::move(value)));
    }
    const Reply offers = chunks(in);
    std::string featured = line(in);
    for (char& c : featured)
        if (c == '#') c = '\n';
    const int32_t offer_id = in.i32();
    const auto p = hotel::catalog::Page::parse(hash);
    if (!p) return;
    check_written(hotel::CatalogPageComposer{1, "NORMAL", *p, offers, {{offer_id, 3}}, featured, offer_id, 1700000000});
}

void price(fuzz::Input& in) {
    const int32_t each = in.i32(), count = in.i32();
    const bool bulk = in.u8() & 1;
    const int64_t total = hotel::discounted_price(each, count, bulk);
    if (each >= 0 && count >= 0 && (total < 0 || total > int64_t(each) * count)) __builtin_trap();
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    fuzz::Input in(data, size);
    while (!in.empty()) {
        switch (in.u8() % 4) {
            case 0: index(in); break;
            case 1: offer(in); break;
            case 2: page(in); break;
            case 3: price(in); break;
        }
    }
    return 0;
}
