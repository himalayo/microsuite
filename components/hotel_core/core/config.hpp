// Settings shared by every protocol. Protocol-specific limits live in their own module.
#pragma once

#include <cstddef>
#include <cstdint>

namespace core {

constexpr int64_t US_PER_S = 1000000;
constexpr int SESSION_TTL_S = 900;    // default and maximum session lifetime
constexpr int SESSION_TTL_MIN_S = 5;  // shortest lifetime a client may request
// Table sizes. The defaults fit the ESP32's RAM; another platform can raise them by defining these for every file it builds (the
// Linux build does, in linux/CMakeLists.txt).
#ifndef HOTEL_MAX_SESSIONS
#define HOTEL_MAX_SESSIONS 8
#endif
#ifndef HOTEL_MAX_ROOMS
#define HOTEL_MAX_ROOMS 32  // in the whole hotel: Arcturus lets each user have 50 (75 in Habbo Club), which the board has no RAM for
#endif
#ifndef HOTEL_MAX_ACCOUNTS
#define HOTEL_MAX_ACCOUNTS HOTEL_MAX_SESSIONS  // the most accounts; the table grows up to it. The board has RAM for about as many
                                               // users as it has sessions
#endif
#ifndef HOTEL_MAX_PENDING_HASHES
#define HOTEL_MAX_PENDING_HASHES 4  // logins and registrations being hashed at once; more get 503 (core/hasher.hpp)
#endif
#ifndef HOTEL_MAX_LOCKOUTS
#define HOTEL_MAX_LOCKOUTS 16  // client addresses whose failed logins are counted at once (api/http.hpp)
#endif
#ifndef HOTEL_REDIS_MAX_QUEUED
#define HOTEL_REDIS_MAX_QUEUED 16  // Redis requests waiting at once; more are refused, as when Redis is down (core/redis.hpp)
#endif
#ifndef HOTEL_MAX_OUTBOX
#define HOTEL_MAX_OUTBOX 64  // packets waiting for one connection's next write; more are refused (hotel::send)
#endif
#ifndef HOTEL_PACKET_CHUNK
#define HOTEL_PACKET_CHUNK 4096  // bytes in each chunk of the packet arena (core/packets.hpp)
#endif
#ifndef HOTEL_PACKET_CHUNKS_KEPT
#define HOTEL_PACKET_CHUNKS_KEPT 2  // empty chunks kept for reuse; more are freed
#endif
#ifndef HOTEL_RESP_MAX_BULK
#define HOTEL_RESP_MAX_BULK (16 * 1024)  // the longest string a Redis reply may hold (core/resp.hpp)
#endif
#ifndef HOTEL_RESP_MAX_ITEMS
#define HOTEL_RESP_MAX_ITEMS 1024  // the most items in one array of a Redis reply: an HGETALL gives two per field
#endif
#ifndef HOTEL_MAX_INVENTORY_ITEMS
#define HOTEL_MAX_INVENTORY_ITEMS 50  // furniture in one user's inventory (hotel/inventory/items.hpp); Arcturus has no limit
#endif
#ifndef HOTEL_MAX_ROOM_ITEMS
#define HOTEL_MAX_ROOM_ITEMS 50  // furniture placed in one room (hotel/rooms/furniture.hpp); Arcturus's hotel.room.furni.max is 2500
#endif
#ifndef HOTEL_WIRED_MAX_QUEUED
#define HOTEL_WIRED_MAX_QUEUED 32  // events a room's wired keeps for its next ticks (hotel/wired/engine.hpp); Turbo's MaxQueuedEvents is 1024
#endif
#ifndef HOTEL_WIRED_MAX_DELAYED
#define HOTEL_WIRED_MAX_DELAYED 64  // delayed effects a room holds at once; Turbo's MaxDelayedEvents is 5000
#endif
#ifndef HOTEL_ACHIEVEMENTS_BATCH
#define HOTEL_ACHIEVEMENTS_BATCH 16  // achievements read at a time (HSCAN's COUNT) for the lists (hotel/users/achievements.hpp)
#endif
#ifndef HOTEL_MAX_OUT_PACKET
#define HOTEL_MAX_OUT_PACKET (48 * 1024)  // the longest packet sent (hotel::send): the catalog's index for staff, with every page, is
                                          // about 38 KB of the base database's
#endif
#ifndef HOTEL_CHATLOG_LINES
#define HOTEL_CHATLOG_LINES 20  // room chat the mod tool keeps of each room and of each user (hotel/moderation/chatlog.hpp); Arcturus
                                // shows 150 of its database's
#endif
#ifndef HOTEL_MAX_TICKETS
#define HOTEL_MAX_TICKETS 16  // calls for help open at once (hotel/moderation/tickets.hpp); more are not taken
#endif
#ifndef HOTEL_MAX_FORUM_THREADS
#define HOTEL_MAX_FORUM_THREADS 16  // group forum threads kept, over every group (hotel/forums/forum.hpp); more are not started
#endif
#ifndef HOTEL_MAX_FORUM_POSTS
#define HOTEL_MAX_FORUM_POSTS 64  // and posts, over every thread
#endif
#ifndef HOTEL_MAX_FORUM_TEXT
#define HOTEL_MAX_FORUM_TEXT (24 * 1024)  // and bytes of their subjects and messages (a post is up to 4000 characters)
#endif
#ifndef HOTEL_MAX_PETS
#define HOTEL_MAX_PETS 32  // pets kept, in rooms and inventories (hotel/pets/pet.hpp); more are not loaded
#endif
#ifndef HOTEL_MAX_BOTS
#define HOTEL_MAX_BOTS 32  // bots kept, in rooms and inventories (hotel/bots/bot.hpp); more are not loaded
#endif
#ifndef HOTEL_MAX_MARKET_OFFERS
#define HOTEL_MAX_MARKET_OFFERS 64  // marketplace offers kept, sold ones included (hotel/marketplace/market.hpp)
#endif
#ifndef HOTEL_MAX_SOCKETS
#define HOTEL_MAX_SOCKETS 7  // the ESP32's httpd max_open_sockets, shared by every endpoint
#endif
constexpr size_t MAX_SESSIONS = HOTEL_MAX_SESSIONS;
constexpr size_t MAX_ROOMS = HOTEL_MAX_ROOMS;
constexpr size_t MAX_ACCOUNTS = HOTEL_MAX_ACCOUNTS;
constexpr size_t MAX_PENDING_HASHES = HOTEL_MAX_PENDING_HASHES;
constexpr size_t MAX_LOCKOUTS = HOTEL_MAX_LOCKOUTS;
constexpr size_t REDIS_MAX_QUEUED = HOTEL_REDIS_MAX_QUEUED;
constexpr size_t MAX_OUTBOX = HOTEL_MAX_OUTBOX;
constexpr size_t RESP_MAX_BULK = HOTEL_RESP_MAX_BULK;
constexpr size_t RESP_MAX_ITEMS = HOTEL_RESP_MAX_ITEMS;
constexpr size_t PACKET_CHUNK = HOTEL_PACKET_CHUNK;
constexpr size_t PACKET_CHUNKS_KEPT = HOTEL_PACKET_CHUNKS_KEPT;
constexpr size_t MAX_INVENTORY_ITEMS = HOTEL_MAX_INVENTORY_ITEMS;
constexpr size_t MAX_ROOM_ITEMS = HOTEL_MAX_ROOM_ITEMS;
constexpr size_t WIRED_MAX_QUEUED = HOTEL_WIRED_MAX_QUEUED;
constexpr size_t WIRED_MAX_DELAYED = HOTEL_WIRED_MAX_DELAYED;
constexpr size_t ACHIEVEMENTS_BATCH = HOTEL_ACHIEVEMENTS_BATCH;
constexpr size_t WIRED_EVENTS_PER_TICK = 64;  // a room's queued events heard on one wired tick, the rest on the next (Turbo's)
constexpr size_t WIRED_DUE_PER_TICK = 64;     // its delayed effects run on one tick, when due (Turbo's MaxScheduledPerTick)
constexpr size_t MAX_OUT_PACKET = HOTEL_MAX_OUT_PACKET;
constexpr size_t CHATLOG_LINES = HOTEL_CHATLOG_LINES;
constexpr size_t MAX_TICKETS = HOTEL_MAX_TICKETS;
constexpr size_t MAX_FORUM_THREADS = HOTEL_MAX_FORUM_THREADS;
constexpr size_t MAX_FORUM_POSTS = HOTEL_MAX_FORUM_POSTS;
constexpr size_t MAX_FORUM_TEXT = HOTEL_MAX_FORUM_TEXT;
constexpr size_t MAX_PETS = HOTEL_MAX_PETS;
constexpr size_t MAX_BOTS = HOTEL_MAX_BOTS;
constexpr size_t MAX_MARKET_OFFERS = HOTEL_MAX_MARKET_OFFERS;
constexpr size_t MAX_SOCKETS = HOTEL_MAX_SOCKETS;  // the most WebSockets open at once on each endpoint
constexpr int64_t AUTH_TIMEOUT_US = 5 * US_PER_S;  // a new WebSocket must authenticate within this

constexpr int32_t MAX_FAVORITE_ROOMS = 30;  // Arcturus's hotel.rooms.max.favorite
constexpr size_t MAX_CLUB_PERIODS = 32;     // a user's Habbo Club periods kept: past it, the oldest (run out) goes

}  // namespace core
