#include "hotel/hotel.hpp"

#include <cstdlib>
#include <cstring>
#include <memory>
#include <utility>
#include <vector>

#include "core/clients.hpp"
#include "core/wipe.hpp"
#include "hotel/catalog/club_gifts.hpp"
#include "hotel/catalog/routes.hpp"
#include "hotel/crafting/crafting.hpp"
#include "hotel/forums/forums.hpp"
#include "hotel/forums/record.hpp"
#include "hotel/groups/handlers.hpp"
#include "hotel/handshake.hpp"
#include "hotel/hotel_view/hotel_view.hpp"
#include "hotel/inventory/record.hpp"
#include "hotel/items/interactions/interactions.hpp"
#include "hotel/login.hpp"
#include "hotel/messenger/friends.hpp"
#include "hotel/moderation/record.hpp"
#include "hotel/navigator/navigator.hpp"
#include "hotel/navigator/record.hpp"
#include "hotel/navigator/routes.hpp"
#include "hotel/bots/bots.hpp"
#include "hotel/marketplace/marketplace.hpp"
#include "hotel/pets/pets.hpp"
#include "hotel/trading/trading.hpp"
#include "hotel/guides/guides.hpp"
#include "hotel/games/games.hpp"
#include "hotel/wired/wired.hpp"
#include "hotel/rooms/hand_items.hpp"
#include "hotel/protocol/codec.hpp"
#include "hotel/protocol/composer.hpp"
#include "hotel/rooms/listeners.hpp"
#include "hotel/rooms/record.hpp"
#include "hotel/rooms/routes.hpp"
#include "hotel/users/achievement_rules.hpp"
#include "hotel/users/badges.hpp"
#include "hotel/users/club.hpp"
#include "hotel/users/composers.hpp"
#include "hotel/users/record.hpp"
#include "hotel/users/routes.hpp"
#include "hotel/users/talents.hpp"
#include "hotel/users/tour.hpp"
#include "hotel/users/user_events.hpp"
#include "platform/platform.hpp"

namespace hotel {

namespace {

const char* TAG = "hotel";

// Writes the connection's outbox, if it is still the connection it was queued for: the connection may have closed, and its slot
// been reused, since. A new connection has a new serial, and a forgotten slot serial 0.
void flush(Connection& c, uint32_t serial) {
    if (c.serial != serial) return;
    c.flush_posted = false;
    core::PacketList out = std::exchange(c.outbox, {});
    if (c.fd < 0 || c.closing || out.empty()) return;
    if (!platform::ws_send_binaries(c.fd, std::move(out)))
        disconnect(c);
    else
        platform::activity_pulse();
}

}  // namespace

Hotel::Hotel(core::AccountStore& accounts, core::SessionStore& sessions)
    : accounts(accounts),
      sessions(sessions),
      users([this] { schedule_user_changes(*this); }, login_naming(*this)),
      rooms([this](int32_t id) { events.publish(*this, RoomChanged{id}); }),
      friends(users, [this](int32_t a, int32_t b) { events.publish(*this, FriendsChanged{a, b}); }),
      groups([this](int32_t id) { events.publish(*this, GroupChanged{id}); }),
      forums({.on_thread = [this](int32_t id) { events.publish(*this, ForumThreadChanged{id}); },
              .on_post = [this](int32_t id) { events.publish(*this, ForumPostChanged{id}); },
              .on_views = [this](int32_t id) { events.publish(*this, ForumViewsChanged{id}); }}),
      moderation([this](int32_t id) { events.publish(*this, TicketChanged{id}); }),
      pets([this](int32_t id) { events.publish(*this, PetChanged{id}); }),
      bots([this](int32_t id) { events.publish(*this, BotChanged{id}); }),
      marketplace([this](int32_t id) { events.publish(*this, MarketOfferChanged{id}); }) {
    core::wipe_json_on_free();  // passwords, tokens and users' records pass through cJSON (core/wipe.hpp)
    // The hotel's own listeners, in the order they are told: what a listener sends goes out in this order.
    listen_rooms(*this);              // rooms follow the users in them (hotel/rooms/listeners.hpp)
    listen_messenger(events);         // friends told of a user's changes; a removed user's friendships gone
    listen_groups(*this);             // a group's rights and badges in its room; a removed user's or room's groups gone
    listen_forums(*this);             // a removed group's forum gone
    listen_bots(*this);               // bots in their rooms, loaded before the pets, and their chat timers
    listen_pets(*this);               // pets in their rooms: loaded, shown, living on its ticks, put away
    listen_wired(*this);
    listen_hand_items(*this);
    listen_guides(*this);             // logging out ends one's guide session
    listen_trading(*this);            // a trade ends with its room; its cooldown starts at login
    listen_login(*this);              // a removed user logged out, after the others let go; the login follows a rename
    items::listen(rooms.events);      // what each kind of furniture does (hotel/items/interactions/)
    listen_achievement_rules(*this);  // what counts toward which achievement
    listen_talents(events);           // talent tracks, which follow achievements
    listen_club_gifts(events);        // the monthly club gift's notice
    listen_badges(events);            // the staff badges a user may keep
    listen_tour(*this);               // the new-user tour, from its first step at every login
    listen_moderation(*this);         // the mod tool for staff and a sanction's status at login; chat logged; bans kept out
    listen_navigator(events);         // the default saved searches, last of the login packets
    // What each module saves of a user or a room (hotel/common/record.hpp), in the order it is written.
    listen_user_record(events);
    inventory::listen_record(events);
    listen_trading_record(*this);     // after the inventory's: what is offered is saved among the items it writes
    listen_navigator_record(events);
    listen_rooms_record(*this);
    listen_user_moderation_records(*this);
    listen_user_forum_records(*this);

    // Each module's packets.
    route_login(router);
    route_handshake(router);
    route_hotel_view(router);
    route_crafting(router);
    route_users(router);
    route_messenger(router);
    route_navigator(router);
    route_rooms(router);
    items::route(router);
    route_catalog(router);
    route_groups(router);
    route_forums(router);
    route_pets(router);
    route_bots(router);
    route_trading(router);
    route_guides(router);
    route_wired(router);
    route_games(router);
    route_marketplace(router);
    route_moderation(router);
    commands_api::listen(*this);  // a client's commands, gone with it
    rooms_api::listen(*this);  // the lines a client intercepts, said when it goes
}

void start(Hotel& h) { listen_ended_sessions(h); }

bool on_open(Hotel& h, int conn) {
    Connection* c = h.clients.add(conn);
    if (!c) return false;
    c->serial = ++h.next_serial;
    return true;
}

bool on_message(Hotel& h, int conn, std::span<const uint8_t> bytes) {
    Connection* c = h.clients.find(conn);
    if (!c || bytes.size() > MAX_IN_PACKET) return false;
    if (c->closing) return true;  // on its way out (replaced by a newer login, or its user removed): nothing more from it
    Reader r{bytes, c->revision};
    const int32_t size = r.i32();
    const int16_t header = r.i16();
    if (!r.ok() || size != int32_t(bytes.size()) - 4) return false;
    const uint16_t id = packet_id(c->revision, uint16_t(header));
    if (!id) return true;  // none the hotel knows in the connection's revision: ignored, as an unknown packet is
    h.in_message = true;
    platform::heap_probe("in", id);
    const bool ok = h.router.dispatch(h, *c, id, r);
    h.in_message = false;
    // What the packet started on the rooms' asynchronous bus (a chat line, a walk) goes on now, after its handler and before its
    // replies are flushed, so they leave together.
    h.rooms.async_events.drain(h);
    platform::heap_probe("in done", id);
    return ok;
}

void on_closed(Hotel& h, int conn) {
    if (Connection* c = h.clients.find(conn)) release_user(h, *c);
    h.clients.forget(conn);
}

void housekeeping(Hotel& h, int64_t now_us) {
    for (Connection& c : h.clients) {
        if (c.fd >= 0 && !c.authed && !c.closing && now_us >= c.auth_deadline_us) disconnect(c);
        if (!c.outbox.empty() && !c.flush_posted) flush(c, c.serial);  // its flush could not be posted
    }
    expire_club(h.users, now_us / core::US_PER_S);
    h.events.publish(h, Housekeeping{now_us / core::US_PER_S});
    h.api.housekeeping();
    flush_user_changes(h);  // in case posting the flush failed
}

namespace {

bool outbox_full(const Connection& c) {
    if (c.outbox.size() < core::MAX_OUTBOX) return false;
    LOGW(TAG, "%u packets already waiting for connection %d: one dropped", unsigned(c.outbox.size()), c.fd);
    return true;
}

void enqueue(Connection& c, core::Packet* out) {
    c.outbox.push(out);
    // One flush per connection however many packets it gets meanwhile. When the post fails, housekeeping flushes it.
    if (!c.flush_posted) c.flush_posted = platform::post([conn = &c, serial = c.serial] { flush(*conn, serial); });
}

// A packet of size bytes onto the connection's outbox, write(bytes) filling it in: send's limits, and its flush. False, nothing
// queued, when write does.
template <class Write>
bool queue(Connection& c, size_t size, Write write) {
    if (size > MAX_OUT_PACKET) {
        LOGW(TAG, "packet of %u bytes is over the %u byte limit", unsigned(size), unsigned(MAX_OUT_PACKET));
        return false;
    }
    if (outbox_full(c)) return false;
    core::Packet* out = core::allocate_packet(size);
    if (!out) {
        LOGW(TAG, "no memory for a packet of %u bytes", unsigned(size));
        return false;
    }
    if (!write(std::span<uint8_t>(out->bytes(), size))) {
        core::release_packet(out);
        return false;
    }
    enqueue(c, out);
    return true;
}

}  // namespace

bool send(Connection& c, const Composer& packet) {
    // Serialized now, while the real composer exists: copying a Composer would slice off its body(). Written straight into the packet
    // arena's free space, its size found as it goes: composed once. Only one longer than that space (a catalog page, an inventory
    // fragment) is measured first, and written again into a packet of exactly its size.
    if (outbox_full(c)) return false;
    if (const std::span<uint8_t> space = core::packet_space(); !space.empty()) {
        Writer w{space.first(std::min(space.size(), MAX_OUT_PACKET)), c.revision};
        if (packet.compose(w)) {
            enqueue(c, core::commit_packet(w.size()));
            return true;
        }
        if (!w.full()) return false;  // it does not compose (the revision has no such packet), however big the buffer
    }
    Writer m = Writer::measuring(c.revision);
    if (!packet.compose(m)) return false;
    return queue(c, m.size(), [&](std::span<uint8_t> out) {
        Writer w{out, c.revision};
        return packet.compose(w) && w.size() == out.size();
    });
}

bool SharedPacket::send(Connection& c) {
    Composed& p = by_revision_[size_t(c.revision)];
    if (!std::exchange(p.tried, true)) {
        Writer m = Writer::measuring(c.revision);
        if (packet_.compose(m) && m.size() > 0) {
            p.bytes.resize(m.size());
            Writer w{p.bytes, c.revision};
            if (!packet_.compose(w) || w.size() != p.bytes.size()) p.bytes.clear();
        }
    }
    if (p.bytes.empty()) return false;
    return queue(c, p.bytes.size(), [&p](std::span<uint8_t> out) {
        std::memcpy(out.data(), p.bytes.data(), out.size());
        return true;
    });
}

void broadcast(Hotel& h, const Composer& packet) {
    SharedPacket shared{packet};
    for (Connection& c : h.clients)
        if (c.fd >= 0 && c.user && !c.closing) shared.send(c);
}

Connection* connection_of(const User& u) { return u.connection && !u.connection->closing ? u.connection : nullptr; }

void send_to(User& u, const Composer& p) {
    if (Connection* c = connection_of(u)) send(*c, p);
}

void alert(User& u, std::string message) { send_to(u, GenericAlertComposer{std::move(message)}); }

void disconnect(Connection& c) { core::client_close(c); }

bool query_for(Hotel& h, const User& user, std::vector<core::redis::Command> commands, UserReply done) {
    User* u = h.users.find(user.ref());
    if (!u || u->queries_waiting >= MAX_QUERIES_PER_USER) return false;
    u->queries_waiting++;
    const bool queued = core::redis::query(std::move(commands), [&h, ref = user.ref(), done = std::move(done)](core::redis::Result& r) {
        User* u = h.users.find(ref);
        if (!u) return;
        u->queries_waiting--;
        done(h, *u, r);
    });
    if (!queued) u->queries_waiting--;
    return queued;
}

bool remove_user(Hotel& h, UserRef ref) {
    User* u = h.users.find(ref);
    if (!u) return false;
    h.events.publish(h, UserRemoving{*u});
    if (h.users.remove(ref)) return true;
    LOGE(TAG, "user %ld still linked after UserRemoving: not removed", long(ref.id));
    return false;
}

}  // namespace hotel
