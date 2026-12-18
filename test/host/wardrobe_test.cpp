// host_test: link hotel_core
// Host tests for the Redis protocol code (core/resp.hpp), the clothing definitions read from Redis (hotel/users/clothing.hpp), the
// WardrobeComponent with its saved outfits, and UserClothesComposer. Run with scripts/host_test.sh.
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "core/resp.hpp"
#include "hotel/inventory/composers.hpp"
#include "hotel/inventory/wardrobe.hpp"
#include "hotel/users/users.hpp"
#include "hotel/protocol/composer.hpp"
#include "hotel/users/clothing.hpp"

using core::resp::Reply;

namespace {

int g_failures = 0;

#define CHECK(cond)                                                                \
    do {                                                                           \
        if (!(cond)) {                                                             \
            std::fprintf(stderr, "  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            g_failures++;                                                          \
        }                                                                          \
    } while (0)

// A Source for resp::read_reply over a fixed string, standing in for the socket.
class StringSource {
public:
    explicit StringSource(std::string data) : data_(std::move(data)) {}
    bool line(std::string& out) {
        const size_t at = data_.find("\r\n", pos_);
        if (at == std::string::npos) return false;
        out = data_.substr(pos_, at - pos_);
        pos_ = at + 2;
        return true;
    }
    bool exact(size_t n, std::string& out) {
        if (data_.size() - pos_ < n) return false;
        out = data_.substr(pos_, n);
        pos_ += n;
        return true;
    }
    bool at_end() const { return pos_ == data_.size(); }

private:
    std::string data_;
    size_t pos_ = 0;
};

bool parse(const std::string& data, Reply& out) {
    StringSource src(data);
    return core::resp::read_reply(src, out) && src.at_end();
}

Reply bulk(std::string s) {
    Reply r;
    r.type = Reply::Type::Bulk;
    r.str = std::move(s);
    return r;
}
Reply nil() { return Reply{}; }
Reply array(std::vector<Reply> items) {
    Reply r;
    r.type = Reply::Type::Array;
    r.items = std::move(items);
    return r;
}

// ---- RESP ----

void encode_command() {
    CHECK(core::resp::encode({"HMGET", "clothing:1", "name", "setid"}) ==
          "*4\r\n$5\r\nHMGET\r\n$10\r\nclothing:1\r\n$4\r\nname\r\n$5\r\nsetid\r\n");
    CHECK(core::resp::encode({"SET", "k", ""}) == "*3\r\n$3\r\nSET\r\n$1\r\nk\r\n$0\r\n\r\n");
    CHECK(core::resp::encode({"SET", "k", std::string("a\r\nb", 4)}) == "*3\r\n$3\r\nSET\r\n$1\r\nk\r\n$4\r\na\r\nb\r\n");
}

void parse_simple_replies() {
    Reply r;
    CHECK(parse("+OK\r\n", r) && r.type == Reply::Type::Status && r.str == "OK");
    CHECK(parse("-WRONGPASS invalid username-password pair\r\n", r) && r.type == Reply::Type::Error &&
          r.str == "WRONGPASS invalid username-password pair");
    CHECK(parse(":-42\r\n", r) && r.type == Reply::Type::Integer && r.integer == -42);
    CHECK(parse("$5\r\nhello\r\n", r) && r.is_bulk() && r.str == "hello");
    CHECK(parse("$0\r\n\r\n", r) && r.is_bulk() && r.str.empty());
    CHECK(parse("$4\r\na\r\nb\r\n", r) && r.str == std::string("a\r\nb", 4));  // a bulk string may contain \r\n
    CHECK(parse("$-1\r\n", r) && r.type == Reply::Type::Nil);
    CHECK(parse("*-1\r\n", r) && r.type == Reply::Type::Nil);
}

void parse_arrays() {
    Reply r;
    CHECK(parse("*2\r\n$14\r\nclothing_squid\r\n$4\r\n3356\r\n", r));
    CHECK(r.type == Reply::Type::Array && r.items.size() == 2 && r.items[0].str == "clothing_squid" && r.items[1].str == "3356");
    CHECK(parse("*2\r\n$-1\r\n$-1\r\n", r) && r.items.size() == 2 && r.items[0].type == Reply::Type::Nil);
    CHECK(parse("*0\r\n", r) && r.type == Reply::Type::Array && r.items.empty());
    CHECK(parse("*2\r\n*1\r\n:1\r\n+x\r\n", r) && r.items[0].items[0].integer == 1 && r.items[1].str == "x");
}

void pipelined_replies_read_one_at_a_time() {
    StringSource src("+OK\r\n:7\r\n$1\r\nz\r\n");
    Reply a, b, c;
    CHECK(core::resp::read_reply(src, a) && a.str == "OK");
    CHECK(core::resp::read_reply(src, b) && b.integer == 7);
    CHECK(core::resp::read_reply(src, c) && c.str == "z");
    CHECK(src.at_end());
}

void malformed_replies_fail() {
    Reply r;
    CHECK(!parse("", r));
    CHECK(!parse("\r\n", r));
    CHECK(!parse("?huh\r\n", r));
    CHECK(!parse(":12x\r\n", r));
    CHECK(!parse(":\r\n", r));
    CHECK(!parse("$5\r\nhel", r));          // cut off
    CHECK(!parse("$3\r\nhello\r\n", r));    // longer than it says
    CHECK(!parse("$-2\r\n", r));
    CHECK(!parse("$99999999\r\n", r));      // over MAX_BULK
    CHECK(!parse("*2\r\n:1\r\n", r));       // an item missing
    CHECK(!parse("*99999\r\n", r));         // over MAX_ITEMS
    CHECK(!parse("*1\r\n*1\r\n*1\r\n*1\r\n*1\r\n*1\r\n:1\r\n", r));  // nested deeper than MAX_DEPTH
}

// A string longer than MAX_BULK, up to Redis's own limit, is read past and stands as an error, and what follows it is read.
void too_long_values_are_read_past() {
    // 5 * 4096 - 1 bytes: with its \r\n, read 4096 at a time, the last read holds only the \n.
    const size_t n = 5 * 4096 - 1;
    static_assert(n > core::resp::MAX_BULK, "past what the host build reads");
    const std::string value = "$" + std::to_string(n) + "\r\n" + std::string(n, 'x') + "\r\n";
    Reply r;
    CHECK(parse("*3\r\n$1\r\na\r\n" + value + "$1\r\nb\r\n", r) && r.type == Reply::Type::Array && r.items.size() == 3 &&
          r.items[0].str == "a" && r.items[1].type == Reply::Type::Error && r.items[1].str == core::resp::TOO_LONG &&
          r.items[2].str == "b");
    CHECK(!parse("$" + std::to_string(n) + "\r\n" + std::string(n, 'x') + "\rX", r));  // not ended by \r\n
    CHECK(!parse("$" + std::to_string(n) + "\r\n" + std::string(n, 'x'), r));          // cut off
    CHECK(!parse("$" + std::to_string(core::resp::REDIS_MAX_BULK + 1) + "\r\n", r));    // longer than Redis sends
}

// ---- clothing definitions ----

void clothing_query_command() {
    CHECK(hotel::clothing_query(42) == (core::redis::Command{"HMGET", "clothing:42", "name", "setid"}));
}

void add_clothing_from_replies() {
    std::vector<int32_t> sets;
    std::vector<std::string> names;
    CHECK(hotel::add_clothing(array({bulk("clothing_squid"), bulk("3356")}), sets, names));
    CHECK(hotel::add_clothing(array({bulk("clothing_party"), bulk("3362,3363,x,,-4")}), sets, names));  // bad parts skipped
    CHECK(!hotel::add_clothing(array({nil(), nil()}), sets, names));                                     // unknown id
    CHECK(!hotel::add_clothing(bulk("nope"), sets, names));
    CHECK(!hotel::add_clothing(array({bulk("only one")}), sets, names));
    CHECK((sets == std::vector<int32_t>{3356, 3362, 3363, -4}));
    CHECK((names == std::vector<std::string>{"clothing_squid", "clothing_party"}));
}

void add_clothing_with_no_sets() {
    std::vector<int32_t> sets;
    std::vector<std::string> names;
    CHECK(hotel::add_clothing(array({bulk("clothing_plain"), bulk("")}), sets, names));
    CHECK(sets.empty() && names.size() == 1);
}

// ---- WardrobeComponent ----

void wardrobe_adds_each_clothing_once() {
    hotel::User u;
    hotel::inventory::WardrobeComponent& w = u.inventory.wardrobe;
    CHECK(w.clothing().empty() && !w.owns(1));
    CHECK(w.add_clothing(5));
    CHECK(w.add_clothing(1));
    CHECK(!w.add_clothing(5));
    CHECK(w.owns(1) && w.owns(5) && !w.owns(2));
    CHECK(w.clothing().size() == 2 && w.clothing()[0] == 5 && w.clothing()[1] == 1);
}

void wardrobe_outfits() {
    hotel::User u;
    hotel::inventory::WardrobeComponent& w = u.inventory.wardrobe;
    CHECK(w.save_look(3, "hd-180-1", "M") && w.save_look(1, "hd-600-1", "F"));
    CHECK(!w.save_look(2, "hd-1", "X") && !w.save_look(2, "hd-1", "m") && !w.save_look(2, std::string(257, 'a'), "M"));
    CHECK(w.save_look(3, "ch-210-66", "F"));  // over slot 3, which keeps its place
    CHECK(w.looks().size() == 2 && w.looks()[0].slot == 3 && w.looks()[0].look == "ch-210-66" && w.looks()[0].gender == 'F');
    // Sent by slot
    const auto sent = w.looks_by_slot();
    CHECK(sent.size() == 2 && sent[0]->slot == 1 && sent[1]->slot == 3);
    for (int32_t slot = 100; w.looks().size() < hotel::inventory::WardrobeComponent::MAX_LOOKS; slot++) CHECK(w.save_look(slot, "x", "M"));
    CHECK(!w.save_look(999, "x", "M") && w.save_look(1, "y", "M"));  // full: no new slot, but one there may change
    w.restore_look({1, "z", 'Q'});  // refused as save_look would
    CHECK(w.looks()[1].look == "y");
}

// ---- UserClothesComposer ----

std::vector<uint8_t> compose(const hotel::Composer& c, size_t size = 512) {
    std::vector<uint8_t> buf(size);
    hotel::Writer w(buf);
    if (!c.compose(w)) return {};
    buf.resize(w.size());
    return buf;
}

void composer_empty() {
    auto bytes = compose(hotel::UserClothesComposer{{}, {}});
    hotel::Reader r(bytes);
    CHECK(r.i32() == int32_t(bytes.size() - 4));
    CHECK(r.i16() == int16_t(hotel::packets::out::USER_CLOTHES));
    CHECK(r.i32() == 0 && r.i32() == 0 && r.ok());
    CHECK(bytes.size() == 14);
}

void composer_lists_sets_then_names() {
    std::vector<int32_t> sets{3356, 3362, 3363};
    std::vector<std::string> names{"clothing_squid", "clothing_party"};
    auto bytes = compose(hotel::UserClothesComposer{sets, names});
    hotel::Reader r(bytes);
    r.i32();
    r.i16();
    CHECK(r.i32() == 3);
    CHECK(r.i32() == 3356 && r.i32() == 3362 && r.i32() == 3363);
    CHECK(r.i32() == 2);
    CHECK(r.str() == "clothing_squid" && r.str() == "clothing_party");
    CHECK(r.ok());
    CHECK(r.i16() == 0 && !r.ok());  // nothing after
}

void composer_fails_when_too_big() {
    std::vector<std::string> names(40, std::string(20, 'n'));  // 40 * 22 bytes is over 512
    CHECK(compose(hotel::UserClothesComposer{{}, names}).empty());
}

// hotel::send() sizes each buffer with a measuring Writer, then writes for real into exactly that much.
void measuring_matches_writing() {
    std::vector<int32_t> sets(600, 3356);
    std::vector<std::string> names(589, "clothing_r20_harmonyset");
    const hotel::UserClothesComposer big{sets, names};
    hotel::Writer m = hotel::Writer::measuring();
    CHECK(big.compose(m));
    const size_t size = m.size();
    CHECK(size == 4 + 2 + 4 + 600 * 4 + 4 + 589 * (2 + 23));
    std::vector<uint8_t> buf(size);
    hotel::Writer w{buf};
    CHECK(big.compose(w) && w.size() == size);
    hotel::Reader r(buf);
    CHECK(r.i32() == int32_t(size - 4));
    std::vector<uint8_t> small(size - 1);
    hotel::Writer short_w{small};
    CHECK(!big.compose(short_w));  // one byte short fails rather than overflowing

    const hotel::UserClothesComposer empty{{}, {}};
    hotel::Writer m2 = hotel::Writer::measuring();
    CHECK(empty.compose(m2) && m2.size() == 14);
}

}  // namespace

int main() {
    struct Test {
        const char* name;
        void (*fn)();
    };
    const Test tests[] = {
        {"encode_command", encode_command},
        {"parse_simple_replies", parse_simple_replies},
        {"parse_arrays", parse_arrays},
        {"pipelined_replies_read_one_at_a_time", pipelined_replies_read_one_at_a_time},
        {"malformed_replies_fail", malformed_replies_fail},
        {"too_long_values_are_read_past", too_long_values_are_read_past},
        {"clothing_query_command", clothing_query_command},
        {"add_clothing_from_replies", add_clothing_from_replies},
        {"add_clothing_with_no_sets", add_clothing_with_no_sets},
        {"wardrobe_adds_each_clothing_once", wardrobe_adds_each_clothing_once},
        {"wardrobe_outfits", wardrobe_outfits},
        {"composer_empty", composer_empty},
        {"composer_lists_sets_then_names", composer_lists_sets_then_names},
        {"composer_fails_when_too_big", composer_fails_when_too_big},
        {"measuring_matches_writing", measuring_matches_writing},
    };
    for (const Test& t : tests) {
        const int before = g_failures;
        t.fn();
        std::printf("%s %s\n", g_failures == before ? "ok  " : "FAIL", t.name);
    }
    std::printf("%d failure(s)\n", g_failures);
    return g_failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
