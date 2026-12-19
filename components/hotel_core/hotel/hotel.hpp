// The hotel protocol: one packet per binary WebSocket message, [int32 length of the rest][int16 header][body], big-endian.
// The client logs in with a SECURE_LOGIN packet carrying a token from POST /api/login. Anything wrong with a message closes the
// connection, without a message. A user has at most one connection: a new login replaces the old one.
//
// The platform's WebSocket endpoint feeds connections in through on_open / on_message / on_closed, on the game thread, and refuses
// on its own text messages, fragmented ones and anything over MAX_IN_PACKET, closing the connection.
//
// All of the hotel's state is in one Hotel, which the app owns (app.cpp) and hands to whatever needs it: a function that reads
// users, rooms or friendships takes the Hotel (or the one store it needs), so what depends on what shows in its signature.
#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <vector>

#include "core/accounts.hpp"
#include "core/clients.hpp"
#include "core/config.hpp"
#include "core/redis.hpp"
#include "core/sessions.hpp"
#include "hotel/api/api.hpp"
#include "hotel/events.hpp"
#include "hotel/forums/forum.hpp"
#include "hotel/bots/bot.hpp"
#include "hotel/commands/api.hpp"
#include "hotel/marketplace/market.hpp"
#include "hotel/pets/pet.hpp"
#include "hotel/trading/trading.hpp"
#include "hotel/guides/guides.hpp"
#include "hotel/groups/groups.hpp"
#include "hotel/moderation/moderation.hpp"
#include "hotel/items/definitions.hpp"
#include "hotel/messenger/friend_graph.hpp"
#include "hotel/protocol/connection.hpp"
#include "hotel/protocol/revision.hpp"
#include "hotel/protocol/router.hpp"
#include "hotel/rooms/api.hpp"
#include "hotel/rooms/rooms.hpp"
#include "hotel/users/achievements.hpp"
#include "hotel/users/talents.hpp"
#include "hotel/users/users.hpp"
#include "hotel/wired/engine.hpp"

namespace hotel {

class Composer;

constexpr size_t MAX_IN_PACKET = 512;  // clients only send small packets
// Outgoing packets are allocated at their exact size, so this is only a ceiling (HOTEL_MAX_OUT_PACKET). On the ESP32 the real limit
// is the largest free block of heap (the /ws tick's largest_block), which a packet needs while it waits to be sent.
constexpr size_t MAX_OUT_PACKET = core::MAX_OUT_PACKET;

// The whole hotel: everything that lasts between events. Not copyable or movable: users, rooms and connections are pointed at where
// they are.
struct Hotel {
    // accounts and sessions: the logins its users are (core/accounts.hpp, core/sessions.hpp), which follow a user's rename; an
    // account's name is one no user may take.
    explicit Hotel(core::AccountStore& accounts = core::g_accounts, core::SessionStore& sessions = core::g_sessions);
    Hotel(const Hotel&) = delete;
    Hotel& operator=(const Hotel&) = delete;

    core::AccountStore& accounts;
    core::SessionStore& sessions;
    // Each store tells the events below of its changes (hotel.cpp).
    UserStore users;
    RoomStore rooms;
    FriendGraph friends;
    GroupStore groups;
    ForumStore forums;      // group forums' threads and posts (hotel/forums/forum.hpp)
    Moderation moderation;  // tickets and room chat logs (hotel/moderation/moderation.hpp)
    Pets pets;              // every pet, and the types of those in rooms (hotel/pets/pet.hpp)
    BotStore bots;          // every bot (hotel/bots/bot.hpp)
    Trades trades;          // the trades open (hotel/trading/trading.hpp)
    Guides guides;          // the guide tool: who is on duty, and the requests for help (hotel/guides/guides.hpp)
    MarketStore marketplace;  // the marketplace's offers (hotel/marketplace/market.hpp)
    Wired wired;              // the rooms' wired runs, and the rooms with some due (hotel/wired/engine.hpp)
    items::DefinitionStore item_definitions;  // furniture definitions, from Redis (hotel/items/definitions.hpp)
    AchievementStore achievements;            // the achievements the hotel progresses (hotel/users/achievement_rules.hpp)
    TalentStore talents;                      // the talent tracks, once read (hotel/users/talents.hpp)
    // The /hotel connections. Their slots never move, so a queued send can hold its Connection (see send).
    core::ClientTable<Connection> clients;
    Events events;  // hotel/events.hpp
    Router router;  // which handler each packet goes to (hotel/protocol/router.hpp)
    // The hotel's API (hotel/api/api.hpp): what its clients (chat commands, wired, a socket) ask of the modules, and are told.
    api::Api api{*this};
    commands_api::State commands_api;  // the chat commands the API's clients serve
    rooms_api::State rooms_api;  // what the rooms module keeps for the API's clients: the lines they intercept

    uint32_t next_serial = 0;          // the last Connection::serial given
    // The id the next saved search gets: one sequence for the whole hotel, as Arcturus's users_saved_searches ids (saved where the
    // platform keeps the hotel, so an id is never reused).
    int32_t next_saved_search_id = 1;
    bool user_changes_posted = false;  // a flush of user changes is queued (hotel/users/user_events.hpp)
    // A packet's handler is running (on_message): what it publishes on an asynchronous bus is heard once it returns, in the same
    // turn, before what it sends is flushed, instead of in a turn of its own.
    bool in_message = false;
};

void start(Hotel& h);  // listens for ended sessions (hotel/login.hpp)

// ---- from the platform's endpoint ----
bool on_open(Hotel& h, int conn);                                     // the handshake completed; false refuses the connection (table full)
bool on_message(Hotel& h, int conn, std::span<const uint8_t> bytes);  // one binary message; false closes the connection
void on_closed(Hotel& h, int conn);
void housekeeping(Hotel& h, int64_t now_us);  // once a second: authentication timeouts, club periods that run out

// ---- for the game ----

// Queues one packet for the connection, sent later on the game thread. The packet is serialized immediately, so the composer can be
// a temporary. Packets queued for a connection go out in order, and those queued during one event together, in one write where the
// platform can. Dropped silently when the connection has closed by then; on a send error the connection is closed. False when the
// packet does not fit, there is no memory, or core::MAX_OUTBOX packets are already waiting for the connection.
bool send(Connection& c, const Composer& packet);

// One packet for many connections (a room's, a chat line's hearers): composed once for each revision they speak, the first time a
// connection of it is sent it, and copied for the others, rather than composed again for each. As send, the composer must outlive
// it, and is read only while it is sending.
class SharedPacket {
public:
    explicit SharedPacket(const Composer& packet) : packet_(packet) {}
    SharedPacket(const SharedPacket&) = delete;
    SharedPacket& operator=(const SharedPacket&) = delete;

    // send's, for this packet.
    bool send(Connection& c);

private:
    struct Composed {
        bool tried = false;  // composed already, or found not to compose
        std::vector<uint8_t> bytes;  // empty when it did not
    };
    const Composer& packet_;
    std::array<Composed, REVISIONS> by_revision_;
};

// Sends one packet to every logged-in connection.
void broadcast(Hotel& h, const Composer& packet);

// The user's open connection, or nullptr when they have none.
Connection* connection_of(const User& u);

// send to the user's connection, when they have one.
void send_to(User& user, const Composer& p);

// A message box (GenericAlert) to the user, when online: Arcturus's habbo.alert.
void alert(User& u, std::string message);

// Closes the connection. The user goes offline once its socket has closed, unless they have logged in again.
void disconnect(Connection& c);

// Runs Redis commands for a user. done runs on the game thread with the user looked up again by id, so it never sees one who has
// been removed meanwhile: then it does not run at all. False, without calling done, when the Redis queue is full, or the user has
// MAX_QUERIES_PER_USER waiting.
using UserReply = std::function<void(Hotel& h, User& user, core::redis::Result& result)>;
bool query_for(Hotel& h, const User& user, std::vector<core::redis::Command> commands, UserReply done);
// The most queries query_for has waiting for one user. The Redis queue is the whole hotel's (core::REDIS_MAX_QUEUED): one client's
// packets, each asking Redis something, would otherwise fill it, and every other user's queries would be refused as if Redis were
// down. Past it query_for refuses, as when the queue is full.
constexpr uint32_t MAX_QUERIES_PER_USER = uint32_t(std::min<size_t>(16, std::max<size_t>(8, core::REDIS_MAX_QUEUED / 2)));

// Takes the user out of the hotel: publishes UserRemoving, whose listeners let go of them (the hotel's: out of their room, the
// others told; friendships and friend requests gone, online friends told; logged out, their connections closed), then forgets
// them. Their sessions stay: logging in again with one makes a new user, with a new id. False when there is no such user, or a
// listener left them linked (logged).
bool remove_user(Hotel& h, UserRef ref);

}  // namespace hotel
