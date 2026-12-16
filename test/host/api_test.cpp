// host_test: link hotel_core, own redis
// Host tests for the hotel's API (hotel/api) as a client sees it: nothing it does runs inside the hotel, and nothing the hotel does
// waits for it. A line it intercepts is held, with the user's lines after it, until its verdict, or until HELD_US goes by; a
// client that does not keep up with what it is sent is disconnected, and what it held is said; a client on a thread of its own
// gets there all the same. A client is served only what it was granted. The typed client (hotel/api/client.hpp) carries each
// call's request and answer, the modules' events, and a status that says why there is no answer. Run with scripts/host_test.sh.
#include <chrono>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "fake_redis.hpp"
#include "helpers.hpp"
#include "hotel/api/client.hpp"
#include "hotel/api/codec.hpp"
#include "hotel/rooms/api.hpp"
#include "hotel/rooms/models.hpp"

namespace {

namespace in = hotel::packets::in;
using hotel::User;
using hotel::api::Local;
using hotel::api::Result;
using hotel::api::Status;
namespace rooms = hotel::api::rooms;
namespace users = hotel::api::users;
namespace settings = hotel::api::settings;
namespace commands = hotel::api::commands;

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

// A client that intercepts '!' and keeps the ids of the lines it is told of, answering none.
struct Holder {
    explicit Holder(Local::Runs runs = Local::Runs::Posted)
        : api(g_hotel.api, {.runs = runs, .grants = hotel::api::Grants().module<rooms::Api>()}) {
        api.rooms.on_intercepted([this](const rooms::Intercepted& line) { lines.push_back(line.line_id); });
        api.rooms.intercept({.prefix = "!"});
        fake::run_posted();
    }
    hotel::api::Client api;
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
        holder.api.rooms.verdict({.line_id = holder.lines[0], .taken = false});
        fake::run_posted();
        CHECK((heard(81) == std::vector<std::string>{"!one", "hello"}));  // given back: said, and then what waited behind it

        // Taken: never said; what is behind it is.
        fake::sent.clear();
        say(80, "!two");
        say(80, "after");
        holder.api.rooms.verdict({.line_id = holder.lines[1], .taken = true});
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
        holder.api.rooms.verdict({.line_id = holder.lines[2], .taken = true});  // too late: nothing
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
    hotel_api_Request intercept = hotel_api_Request_init_zero;
    intercept.which_module = hotel_api_Request_rooms_tag;
    intercept.module.rooms.which_call = hotel_rooms_Request_intercept_tag;
    intercept.module.rooms.call.intercept.prefix = const_cast<char*>("!");
    CHECK(send(intercept));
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
        hotel::api::Client client(g_hotel.api, {.runs = Local::Runs::OwnThread, .name = "api_test", .grants = hotel::api::Grants::all()});
        client.rooms.on_intercepted([&client](const rooms::Intercepted& line) { client.rooms.verdict({.line_id = line.line_id, .taken = false}); });
        client.rooms.intercept({.prefix = "!"});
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
    // Each call's status, once answered.
    const auto status_of = [](auto call) {
        std::optional<Status> status;
        CHECK(call([&](Status s) { status = s; }));
        fake::run_posted();
        CHECK(status.has_value());
        return status.value_or(Status::UNAVAILABLE);
    };
    const auto count = [](hotel::api::Client& c) {
        return [&c](auto got) { return c.users.count_online({}, [got](const Result<users::Count>& r) { got(r.status); }); };
    };
    const auto alert = [](hotel::api::Client& c) {
        return [&c](auto got) { return c.users.alert({.user_id = 1, .text = "hi"}, [got](const Result<users::Done>& r) { got(r.status); }); };
    };
    const auto active = [](hotel::api::Client& c) {
        return [&c](auto got) { return c.rooms.count_active({}, [got](const Result<rooms::Count>& r) { got(r.status); }); };
    };
    {
        hotel::api::Client none(g_hotel.api, {.runs = Local::Runs::Posted});
        CHECK(status_of(count(none)) == Status::REFUSED);
        CHECK(status_of(active(none)) == Status::REFUSED);
    }
    {
        hotel::api::Client some(g_hotel.api, {.runs = Local::Runs::Posted,
                                              .grants = hotel::api::Grants().module<rooms::Api>().allow<users::CountOnline>()});
        CHECK(status_of(count(some)) == Status::OK);
        CHECK(status_of(active(some)) == Status::OK);
        CHECK(status_of(alert(some)) == Status::REFUSED);
    }
    {
        hotel::api::Client all(g_hotel.api, {.runs = Local::Runs::Posted, .grants = hotel::api::Grants::all()});
        CHECK(status_of(alert(all)) != Status::REFUSED);
    }
    end({});
}

// The typed client: a call's answer read into plain C++ (a oneof's member, repeated messages, strings), NOT_FOUND with no value,
// a request's lists and optional fields carried to the hotel, and a module's event to its handler.
void typed_client() {
    begin();
    User* ann = online(86, "ann");
    User* ben = online(87, "ben");
    if (!ann || !ben) return end({86, 87});
    hotel::Room* room = room_of(*ann);
    if (!room) return end({86, 87});
    enter(86, *room);
    enter(87, *room);
    hotel::api::Client api(g_hotel.api, {.runs = Local::Runs::Posted,
                                         .grants = hotel::api::Grants()
                                                       .module<users::Api>()
                                                       .module<commands::Api>()
                                                       .allow<rooms::GetRoom, rooms::SetRoom, rooms::GetUnits, rooms::Whisper>()});

    // By name (a oneof's member), only one online and in the room.
    std::optional<Result<users::User>> found;
    api.users.get_user({.username = "ANN", .online = true, .room_id = room->id}, [&](const Result<users::User>& r) { found = r; });
    fake::run_posted();
    CHECK(found && found->ok() && found->status == Status::OK);
    if (found && *found) CHECK((*found)->id == ann->id && (*found)->username == "ann" && (*found)->online && (*found)->room_id == room->id);
    found.reset();
    api.users.get_user({.username = "nobody"}, [&](const Result<users::User>& r) { found = r; });
    fake::run_posted();
    CHECK(found && !found->ok() && found->status == Status::NOT_FOUND);

    // Repeated messages back.
    std::vector<int32_t> unit_users;
    api.rooms.get_units({.room_id = room->id}, [&](const Result<rooms::Units>& r) {
        CHECK(r.ok());
        if (r)
            for (const rooms::Unit& u : r->units) unit_users.push_back(u.user_id);
    });
    fake::run_posted();
    CHECK((unit_users == std::vector<int32_t>{ann->id, ben->id}));

    // Optional fields: what is set changes, the rest stays.
    const bool diagonal = room->move_diagonally;
    const int32_t speed = room->roller_speed;
    std::optional<Status> set;
    api.rooms.set_room({.room_id = room->id, .roller_speed = 3}, [&](const Result<rooms::Done>& r) { set = r.status; });
    fake::run_posted();
    CHECK(set == Status::OK && room->roller_speed == 3 && room->move_diagonally == diagonal && speed != 3);

    // Repeated strings out: the messages window, with both.
    fake::sent.clear();
    api.users.show_messages({.user_id = ann->id, .messages = {"one", "two"}});
    fake::run_posted();
    CHECK(headers_sent_to(86).size() == 1);

    // A module's event to its handler: a command registered, said, and its line given to the client.
    std::vector<commands::Invoked> invoked;
    api.commands.on_invoked([&](const commands::Invoked& line) {
        invoked.push_back(line);
        api.commands.outcome({.line_id = line.line_id, .kind = commands::Outcome::Kind::TAKEN});
    });
    std::optional<Status> registered;
    api.commands.register_command({.keys = {"typed", "t"}, .permission = "", .default_ranks = "1111111"},
                                  [&](const Result<commands::Done>& r) { registered = r.status; });
    fake::run_posted();
    CHECK(registered == Status::OK);
    fake::sent.clear();
    say(87, ":T one two");
    fake::run_posted();
    CHECK(invoked.size() == 1);
    if (!invoked.empty())
        CHECK(invoked[0].user_id == ben->id && invoked[0].room_id == room->id &&
              (invoked[0].words == std::vector<std::string>{"T", "one", "two"}));
    CHECK(heard(86).empty());  // taken: not said

    // Refused when not granted, with no value.
    std::optional<Result<settings::Values>> texts;
    api.settings.get_texts({.keys = {"generic.yes"}}, [&](const Result<settings::Values>& r) { texts = r; });
    fake::run_posted();
    CHECK(texts && texts->status == Status::REFUSED && !texts->ok());
    end({86, 87});
}

}  // namespace

int main() {
    return run_tests({{"lines_in_order", lines_in_order}, {"too_slow_is_disconnected", too_slow_is_disconnected}, {"own_thread", own_thread},
                      {"only_what_is_granted", only_what_is_granted}, {"typed_client", typed_client}});
}
