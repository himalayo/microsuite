// host_test: link hotel_core, own redis
// Host tests for the hotel's API (hotel/api) as a client sees it: nothing it does runs inside the hotel, and nothing the hotel does
// waits for it. A line it intercepts is held, with the user's lines after it, until its verdict, or until HELD_US goes by; a
// client that does not keep up with what it is sent is disconnected, and what it held is said; a client on a thread of its own
// gets there all the same. Run with scripts/host_test.sh.
#include <chrono>
#include <string>
#include <thread>
#include <vector>

#include "fake_redis.hpp"
#include "helpers.hpp"
#include "hotel/api/codec.hpp"
#include "hotel/api/local.hpp"
#include "hotel/rooms/api.hpp"
#include "hotel/rooms/models.hpp"

namespace {

namespace in = hotel::packets::in;
using hotel::User;
using hotel::api::Local;

void send_from(int fd, uint16_t header, const std::vector<uint8_t>& body) {
    CHECK(hotel::on_message(g_hotel, fd, packet_with(header, body)));
    fake::run_posted();
}

User* online(int fd, const char* name) {
    CHECK(login(fd, token_for(name)));
    fake::run_posted();
    fake_redis::answer_all(false);
    User* u = g_hotel.users.find_by_username(name);
    CHECK(u != nullptr);
    if (u) u->nux = false;
    return u;
}

hotel::Room* room_of(User& owner) {
    static auto model = [] {
        auto m = hotel::RoomModel::parse("api_model", "0|0|2|0|00000\r\n00000\r\n00000");
        hotel::cache_room_model(m);
        return m;
    }();
    CHECK(model != nullptr);
    hotel::Room* r = g_hotel.rooms.create(owner.id, owner.username(), "Api", "", "api_model", 1, 25, 0);
    CHECK(r != nullptr);
    if (r) r->active = true;
    return r;
}

void enter(int fd, const hotel::Room& room) {
    std::vector<uint8_t> b = i32_body(room.id);
    put_str(b, "");
    send_from(fd, in::ROOM_ENTER, b);
    send_from(fd, in::ROOM_ENTRY_DATA, {});
}

void say(int fd, std::string_view line) {
    std::vector<uint8_t> b;
    put_str(b, line);
    put_i32(b, 0);
    send_from(fd, in::TALK, b);
}

// What fd was told was said, in order, since the last clear.
std::vector<std::string> heard(int fd) {
    std::vector<std::string> out;
    for (const fake::Sent& s : fake::sent) {
        if (s.conn != fd || header_of(s) != out::ROOM_USER_TALK) continue;
        BodyReader r{s.bytes};
        r.i32();
        out.push_back(r.str());
    }
    return out;
}

hotel_api_Request intercept_request(const char* prefix) {
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_rooms_tag;
    r.module.rooms.which_call = hotel_rooms_Request_intercept_tag;
    r.module.rooms.call.intercept.prefix = const_cast<char*>(prefix);
    return r;
}

hotel_api_Request verdict_request(uint32_t line_id, bool taken) {
    hotel_api_Request r = hotel_api_Request_init_zero;
    r.which_module = hotel_api_Request_rooms_tag;
    r.module.rooms.which_call = hotel_rooms_Request_verdict_tag;
    r.module.rooms.call.verdict = {.line_id = line_id, .taken = taken};
    return r;
}

// A client that intercepts '!' and keeps the ids of the lines it is told of, answering none.
struct Holder {
    explicit Holder(Local::Runs runs = Local::Runs::Posted)
        : api(g_hotel.api, {.runs = runs, .grants = hotel::api::Grants().module(hotel_api_Request_rooms_tag)}) {
        api.on_event([this](const hotel_api_Event& e) {
            if (e.which_module == hotel_api_Event_rooms_tag && e.module.rooms.which_event == hotel_rooms_Event_intercepted_tag)
                lines.push_back(e.module.rooms.event.intercepted.line_id);
        });
        api.call(intercept_request("!"));
        fake::run_posted();
    }
    Local api;
    std::vector<uint32_t> lines;
};

void lines_in_order() {
    begin();
    User* ann = online(80, "ann");
    User* ben = online(81, "ben");
    if (!ann || !ben) return end({80, 81});
    hotel::Room* room = room_of(*ann);
    if (!room) return end({80, 81});
    enter(80, *room);
    enter(81, *room);
    {
        Holder holder;
        fake::sent.clear();
        say(80, "!one");
        CHECK(holder.lines.size() == 1 && heard(81).empty());  // held, and the client told, after the hotel was done with it
        say(80, "hello");
        CHECK(holder.lines.size() == 1 && heard(81).empty());  // not intercepted, but behind ann's held line
        say(81, "hi");
        CHECK(heard(80) == std::vector<std::string>{"hi"});  // nobody else waits
        fake::sent.clear();
        holder.api.call(verdict_request(holder.lines[0], false));
        fake::run_posted();
        CHECK((heard(81) == std::vector<std::string>{"!one", "hello"}));  // given back: said, and then what waited behind it

        // Taken: never said; what is behind it is.
        fake::sent.clear();
        say(80, "!two");
        say(80, "after");
        holder.api.call(verdict_request(holder.lines[1], true));
        fake::run_posted();
        CHECK((heard(81) == std::vector<std::string>{"after"}));

        // No verdict in time: given back for the client.
        fake::sent.clear();
        say(80, "!three");
        fake::now_us += hotel::rooms_api::HELD_US - 1;
        hotel::housekeeping(g_hotel, fake::now_us);
        fake::run_posted();
        CHECK(heard(81).empty());
        fake::now_us += 1;
        hotel::housekeeping(g_hotel, fake::now_us);
        fake::run_posted();
        CHECK((heard(81) == std::vector<std::string>{"!three"}));
        holder.api.call(verdict_request(holder.lines[2], true));  // too late: nothing
        fake::run_posted();
        CHECK(heard(81).size() == 1);

        // Disconnected with a line held: it is said.
        fake::sent.clear();
        say(80, "!four");
    }
    fake::run_posted();
    CHECK((heard(81) == std::vector<std::string>{"!four"}));
    end({80, 81});
}

void too_slow_is_disconnected() {
    begin();
    User* ann = online(82, "ann");
    User* ben = online(83, "ben");
    if (!ann || !ben) return end({82, 83});
    hotel::Room* room = room_of(*ann);
    if (!room) return end({82, 83});
    enter(82, *room);
    enter(83, *room);
    // A client that never reads what it is sent: a bare link, its requests encoded by hand.
    auto link = std::make_shared<hotel::api::Link>();
    const hotel::api::ClientId id = g_hotel.api.connect(link, hotel::api::Grants::all());
    const auto send = [&](const hotel_api_Request& request) {
        hotel_api_ToHotel m = hotel_api_ToHotel_init_zero;
        m.which_message = hotel_api_ToHotel_request_tag;
        m.message.request = request;
        hotel::api::Bytes bytes;
        CHECK(hotel::api::encode(hotel_api_ToHotel_fields, &m, bytes));
        return link->to_hotel(std::move(bytes));
    };
    CHECK(send(intercept_request("!")));
    fake::run_posted();
    fake::sent.clear();
    say(82, "!held");
    CHECK(heard(83).empty());
    hotel_api_Request count = hotel_api_Request_init_zero;
    count.which_module = hotel_api_Request_users_tag;
    count.module.users.which_call = hotel_users_Request_count_online_tag;
    size_t sent = 0;
    for (uint32_t i = 1; sent < hotel::api::Link::MAX_QUEUED + 8 && !link->closed(); i++) {
        count.id = i;
        if (!send(count)) {
            fake::run_posted();  // the hotel takes them TAKEN_AT_ONCE at a time
            continue;
        }
        sent++;
    }
    fake::run_posted();
    CHECK(!g_hotel.api.connected(id) && link->closed());  // its answers did not fit: gone
    CHECK((heard(83) == std::vector<std::string>{"!held"}));  // and what it held, said
    CHECK(!send(count));
    end({82, 83});
}

void own_thread() {
    begin();
    User* ann = online(84, "ann");
    User* ben = online(85, "ben");
    if (!ann || !ben) return end({84, 85});
    hotel::Room* room = room_of(*ann);
    if (!room) return end({84, 85});
    enter(84, *room);
    enter(85, *room);
    {
        // Answers on its own thread, as soon as it is told: given back.
        Local client(g_hotel.api, {.runs = Local::Runs::OwnThread, .name = "api_test", .grants = hotel::api::Grants::all()});
        client.on_event([&client](const hotel_api_Event& e) {
            if (e.which_module == hotel_api_Event_rooms_tag && e.module.rooms.which_event == hotel_rooms_Event_intercepted_tag)
                client.call(verdict_request(e.module.rooms.event.intercepted.line_id, false));
        });
        client.call(intercept_request("!"));
        fake::sent.clear();
        const auto wait_for = [](auto done) {
            for (int i = 0; i < 2000 && !done(); i++) {
                fake::run_posted();
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            return done();
        };
        // Its intercept taken first (a line said before then is not its).
        CHECK(wait_for([] { return !g_hotel.rooms_api.interceptors.empty(); }));
        say(84, "!threaded");
        CHECK(wait_for([] { return heard(85) == std::vector<std::string>{"!threaded"}; }));
    }  // waits for its thread
    end({84, 85});
}

// A client is served what it was granted, and refused the rest: nothing, all of a module, or some of its calls.
void only_what_is_granted() {
    begin();
    hotel_api_Request count = hotel_api_Request_init_zero;
    count.which_module = hotel_api_Request_users_tag;
    count.module.users.which_call = hotel_users_Request_count_online_tag;
    hotel_api_Request alert = hotel_api_Request_init_zero;
    alert.which_module = hotel_api_Request_users_tag;
    alert.module.users.which_call = hotel_users_Request_alert_tag;
    alert.module.users.call.alert = {.user_id = 1, .text = const_cast<char*>("hi")};
    hotel_api_Request room = hotel_api_Request_init_zero;
    room.which_module = hotel_api_Request_rooms_tag;
    room.module.rooms.which_call = hotel_rooms_Request_count_active_tag;
    const auto status_of = [](Local& client, const hotel_api_Request& r) {
        hotel_api_Status status = hotel_api_Status_UNAVAILABLE;
        bool answered = false;
        CHECK(client.call(r, [&](const hotel_api_Answer& a) {
            status = a.status;
            answered = true;
        }));
        fake::run_posted();
        CHECK(answered);
        return status;
    };
    {
        Local none(g_hotel.api, {.runs = Local::Runs::Posted});
        CHECK(status_of(none, count) == hotel_api_Status_REFUSED);
        CHECK(status_of(none, room) == hotel_api_Status_REFUSED);
    }
    {
        Local some(g_hotel.api, {.runs = Local::Runs::Posted,
                                 .grants = hotel::api::Grants()
                                               .module(hotel_api_Request_rooms_tag)
                                               .calls(hotel_api_Request_users_tag, {hotel_users_Request_count_online_tag})});
        CHECK(status_of(some, count) == hotel_api_Status_OK);
        CHECK(status_of(some, room) == hotel_api_Status_OK);
        CHECK(status_of(some, alert) == hotel_api_Status_REFUSED);
    }
    {
        Local all(g_hotel.api, {.runs = Local::Runs::Posted, .grants = hotel::api::Grants::all()});
        CHECK(status_of(all, alert) != hotel_api_Status_REFUSED);
    }
    end({});
}

}  // namespace

int main() {
    return run_tests({{"lines_in_order", lines_in_order}, {"too_slow_is_disconnected", too_slow_is_disconnected}, {"own_thread", own_thread},
                      {"only_what_is_granted", only_what_is_granted}});
}
