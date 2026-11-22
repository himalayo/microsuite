#include "hotel/rooms/cycle.hpp"

#include <vector>

#include "hotel/rooms/chat.hpp"
#include "hotel/rooms/composers.hpp"
#include "hotel/rooms/entry.hpp"
#include "hotel/rooms/expressions.hpp"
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
    if (room.units.empty() || !room.model_data) return;
    // Idling, and the chat flood count (Arcturus's per-user part of the room cycle); those idle too long go after this tick.
    std::vector<User*> idle_out;
    for (RoomUnit& u : room.units) {
        if (tick_idle(room, u)) idle_out.push_back(u.user);
        if (g_odd_tick) forget_chat(*u.user);
    }
    // Signs: each shown once, in a status of its own, then dropped (Arcturus's cycleRoomUnit).
    for (size_t i = 0; i < room.units.size(); i++) {
        if (!room.units[i].sign) continue;
        const uint16_t only[] = {uint16_t(i)};
        send_room(room, RoomUserStatusComposer{room.units, only});
        room.units[i].sign.reset();
    }
    std::vector<uint16_t> updated;
    for (size_t i = 0; i < room.units.size(); i++)
        if (step_unit(room, room.units[i])) updated.push_back(uint16_t(i));
    if (!updated.empty()) {
        send_room(room, RoomUserStatusComposer{room.units, updated});
        for (const uint16_t i : updated) {  // as Arcturus's composer: the next status starts from here
            RoomUnit& u = room.units[i];
            u.prev_x = u.x;
            u.prev_y = u.y;
            u.prev_z = u.z;
        }
    }
    for (User* u : idle_out) leave_room(h, *u, true);
}

}  // namespace

void cycle_rooms(Hotel& h) {
    g_odd_tick = !g_odd_tick;
    for (Room& room : h.rooms.all())
        if (!room.units.empty()) cycle_room(h, room);
}

}  // namespace hotel
