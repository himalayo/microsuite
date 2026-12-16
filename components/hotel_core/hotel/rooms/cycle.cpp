#include "hotel/rooms/cycle.hpp"

#include <vector>

#include "core/clock.hpp"
#include "hotel/rooms/chat.hpp"
#include "hotel/rooms/composers.hpp"
#include "hotel/rooms/entry.hpp"
#include "hotel/rooms/expressions.hpp"
#include "hotel/rooms/furniture.hpp"
#include "hotel/rooms/walking.hpp"
#include "hotel/hotel.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

namespace {

bool g_odd_tick = false;  // flood counts go down every other tick, once a second

void cycle_room(Hotel& h, Room& room) {
    // First those who stepped onto the door on the last tick: out, to the hotel view.
    for (size_t i = room.units.size(); i-- > 0;)
        if (room.units[i].leaving_by_door) leave_room(h, *room.units[i].user, true);
    if (!room.has_users() || !room.model_data) return;
    h.rooms.events.publish(h, RoomTicked{room});  // the furniture's turn (hotel/items/interactions/)
    // Idling, and the chat flood count (Arcturus's per-user part of the room cycle); those idle too long go after this tick.
    std::vector<User*> idle_out;
    const int64_t now_s = core::now_us() / core::US_PER_S;
    for (RoomUnit& u : room.users()) {
        if (tick_idle(room, u)) idle_out.push_back(u.user);
        tick_effect(room, u, now_s);
        if (g_odd_tick) forget_chat(*u.user);
    }
    // Signs: each shown once, in a status of its own, then dropped (Arcturus's cycleRoomUnit).
    for (size_t i = 0; i < room.units.size(); i++) {
        if (!room.units[i].sign) continue;
        const uint16_t only[] = {uint16_t(i)};
        send_room(room, RoomUserStatusComposer{room.units, only});
        status_sent(room.units[i]);
        room.units[i].sign.reset();
    }
    std::vector<uint16_t> updated;
    for (size_t i = 0; i < room.units.size(); i++)
        if (step_unit(h, room, room.units[i])) updated.push_back(uint16_t(i));
    h.rooms.events.publish(h, UnitsStepped{room, updated});  // what its pets do (hotel/pets/)
    if (!updated.empty()) {
        send_room(room, RoomUserStatusComposer{room.units, updated});
        for (const uint16_t i : updated) status_sent(room.units[i]);
    }
    h.rooms.events.publish(h, StepsShown{room});  // who walked up to a pet respects it (hotel/pets/)
    for (User* u : idle_out) leave_room(h, *u, true);
}

}  // namespace

void cycle_rooms(Hotel& h) {
    g_odd_tick = !g_odd_tick;
    static int64_t ticks = 0;  // Arcturus's cleaner runs on a clock of its own; here, every so many room ticks
    if (++ticks % (INACTIVE_ROOMS_EVERY_S * 1000000 / ROOM_TICK_US) == 0) clear_inactive_rooms(h);
    for (Room& room : h.rooms.all())
        if (room.has_users()) cycle_room(h, room);
}

}  // namespace hotel
