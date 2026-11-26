// The catalog: Arcturus's CatalogManager, without holding it. scripts/load_catalog.py puts the catalog in Redis already worked into
// the shapes the client is sent (its docstring has the keys), and the hotel reads only what one request needs: the page tree for the
// index, one page's offers to show it, one offer to buy it. Nothing of it stays in RAM between requests.
//
// The tree and the offers are lines of tab-separated fields (load_catalog.py's FORMAT), read here into views of the Redis reply that
// holds them, with no copies: a reader keeps that reply alive while it uses them.
#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/resp.hpp"

namespace hotel {
class Writer;
}  // namespace hotel

namespace hotel::catalog {

// ---- reading lines ----

// The field after the last one read, up to the next tab.
class Fields {
public:
    explicit Fields(std::string_view line) : rest_(line) {}
    bool done() const { return done_; }
    std::string_view next();
    std::optional<int32_t> next_i32();  // the next field as a whole decimal int32, or nullopt (and the field is used either way)
    std::optional<bool> next_flag();    // "0" or "1"

private:
    std::string_view rest_;
    bool done_ = false;
};

// Every line of a chunked list (catalog:index, catalog:offers:<id>): the chunks are bulks of whole lines, each ended by '\n'. A reply
// that is not an array of bulks has no lines.
template <class F>
void for_each_line(const core::resp::Reply& chunks, F&& f) {
    if (chunks.type != core::resp::Reply::Type::Array) return;
    for (const core::resp::Reply& c : chunks.items) {
        if (c.type != core::resp::Reply::Type::Bulk) continue;
        std::string_view s = c.str;
        while (!s.empty()) {
            const size_t nl = s.find('\n');
            f(s.substr(0, nl));
            s = nl == std::string_view::npos ? std::string_view{} : s.substr(nl + 1);
        }
    }
}

// Java's String.split, which the layouts use on texts: a string with no separator is itself; trailing empty parts are dropped.
std::vector<std::string_view> java_split(std::string_view s, std::string_view separator);

// ---- the index ----

// A page in catalog:index: what CatalogPagesList sends of it, and what decides who sees it.
struct IndexEntry {
    int32_t depth = 0;  // 0 for the root's children
    int32_t id = 0;
    bool visible = false, enabled = false;
    int32_t min_rank = 0;
    bool club_only = false;
    int32_t icon_image = 0;
    std::string_view caption_save, caption;
    std::string_view offer_ids;  // comma-separated, as the client is sent them

    static std::optional<IndexEntry> parse(std::string_view line);
};

// The pages a user sees, in catalog:index order, as Arcturus's getCatalogPages from the root down: visible, of a rank at most theirs,
// club only when they have club, and under pages they see. Lines that do not parse, or that are deeper than their place in the tree
// allows, are left out, with what is under them. Holds a count per page seen, and views of chunks, which must outlive it.
class IndexView {
public:
    IndexView(const core::resp::Reply& chunks, int32_t rank, bool club);

    int32_t top() const { return top_; }  // how many of the root's children are seen
    size_t size() const { return children_.size(); }
    // f(entry, children) for each page seen, in order: children is how many of the pages right under it are seen.
    template <class F>
    void for_each(F&& f) const {
        size_t i = 0;
        each_seen([&](const IndexEntry& e) { f(e, int32_t(children_[i++])); });
    }

private:
    template <class F>
    void each_seen(F&& f) const;

    const core::resp::Reply& chunks_;
    int32_t rank_;
    bool club_;
    std::vector<uint32_t> children_;
    int32_t top_ = 0;
};

// ---- pages ----

// catalog:page:<id>: what CatalogPage needs of a page.
struct Page {
    std::string layout;  // page_layout, as in the database
    int32_t min_rank = 1;
    bool visible = true, enabled = true, club_only = false;
    std::string header, teaser, special;              // page_headline, page_teaser, page_special: images
    std::string text1, text2, details, text_teaser;  // page_text1, page_text2, page_text_details, page_text_teaser

    // From HGETALL's reply; nullopt when there is no such page (an empty hash) or a number does not parse.
    static std::optional<Page> parse(const core::resp::Reply& hash);
    bool frontpage() const { return layout == "frontpage" || layout == "frontpage_featured"; }  // with the featured slots
};

// The page's layout fields, as Arcturus's layout class for page.layout serializes them: its name for the client, its images, its
// texts, and for some a few fields more. A layout Arcturus does not know is default_3x3, as it loads one.
void write_layout(Writer& w, const Page& page);

// ---- offers ----

struct Product {
    int32_t definition_id = 0;
    int32_t amount = 1;  // how many one purchase of the offer gives: getItemAmount
    char type = 's';     // the definition's type as the client is sent it, lower case: s, i, e, b, r, h or p
    int32_t sprite_id = 0;
    std::string_view name, interaction;  // item_name; interaction_type, lower case
    int32_t effect_male = 0, effect_female = 0;
};

// An offer: a catalog_items row, worked out as Arcturus's CatalogItem.
struct Offer {
    int32_t id = 0, page_id = 0;  // page_id: the page it is from, which may not be the one it is shown on (includes)
    std::string_view name;        // catalog_name
    int32_t credits = 0, points = 0, points_type = 0;
    int32_t amount = 1;
    int32_t limited_stack = 0;  // a limited edition of that many when > 0
    bool club_only = false;
    bool bulk = false;  // may be bought many at once, with the discount: Arcturus's haveOffer
    bool allow_gift = false;
    int32_t offer_id = -1;
    std::string_view extradata;
    std::vector<Product> products;  // the furniture it gives, without those Redis has no definition for

    bool limited() const { return limited_stack > 0; }
    static std::optional<Offer> parse(std::string_view line);
};

// CatalogItem.serialize: what the client is sent of an offer, on its page and once bought. sold: limited editions sold so far.
// on_page false leaves out the [bool][str image] Arcturus ends it with: PurchaseOK's parser (Nitro's PurchaseOKMessageOfferData)
// stops before them, so they would only be bytes it never reads.
void write_offer(Writer& w, const Offer& offer, int32_t sold, bool on_page = true);

// catalog:offer's value: the page an offer is bought from (its rank and layout), then the offer.
struct PurchaseEntry {
    int32_t page_min_rank = 1;
    std::string_view page_layout;
    Offer offer;

    static std::optional<PurchaseEntry> parse(std::string_view value);
};

// ---- the front page ----

// A line of catalog:featured: CatalogFeaturedPage.
struct Featured {
    int32_t slot = 0;
    std::string_view caption, image;
    int32_t type = 0;  // 0 page name, 1 page id, 2 product name: what value is
    std::string_view value;
    int32_t expire = -1;  // expire_timestamp

    static std::optional<Featured> parse(std::string_view line);
};

// ---- Redis ----

inline std::string page_key(int32_t id) { return "catalog:page:" + std::to_string(id); }
inline std::string offers_key(int32_t page_id) { return "catalog:offers:" + std::to_string(page_id); }
constexpr const char* INDEX_KEY = "catalog:index";
constexpr const char* OFFER_KEY = "catalog:offer";  // field "<page>:<offer>"
constexpr const char* FEATURED_KEY = "catalog:featured";
constexpr const char* GIFTS_KEY = "catalog:gifts";
constexpr const char* SOLD_KEY = "catalog:sold";  // offer id -> limited editions sold
constexpr const char* CLUB_GIFTS_KEY = "catalog:club_gifts";  // the club_gift page's offers
// The most bytes in a chunk of catalog:index or catalog:offers:<id>: load_catalog.py's CHUNK.
constexpr size_t CHUNK = 8000;
// The chunks of a list read at most: about what one packet can hold, as a packet takes about as many bytes as the lines it is
// written from. A page with more (the base database's page 698, which includes 32 others, has 14) is shown cut, rather than have
// the board hold more than it can send.
size_t max_chunks();

// ---- IndexView ----

template <class F>
void IndexView::each_seen(F&& f) const {
    int32_t hidden_at = INT32_MAX;  // the depth of the last page not seen: those under it are not either
    int32_t deepest = -1;           // the depth of the last page seen: the next may be at most one under it
    for_each_line(chunks_, [&](std::string_view line) {
        const std::optional<IndexEntry> e = IndexEntry::parse(line);
        if (!e || e->depth < 0) return;
        if (e->depth > hidden_at) return;
        hidden_at = INT32_MAX;
        if (e->depth > deepest + 1 || !e->visible || e->min_rank > rank_ || (e->club_only && !club_)) {
            hidden_at = e->depth;
            return;
        }
        deepest = e->depth;
        f(*e);
    });
}

}  // namespace hotel::catalog
