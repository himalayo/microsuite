// What rooms keep of each user (User::room_state), in RAM only: which room they are entering or waiting at the door of, what a ban
// left behind, and room chat's flood control. Where the user is, User::room, is the user's own, which much of the hotel reads.
#pragma once

#include <cstdint>

namespace hotel {

struct UserRoomState {
    // The room the user asked to enter and has not finished entering (Arcturus's loadingRoom), 0 when none (hotel/rooms/entry.hpp).
    int32_t loading_room = 0;
    // The room a ban took the user out of, and the unit they had there. Arcturus's ban removes the user's unit but leaves the room as
    // their current one, so the next room entry or hotel view takes them out of it again, which tells the room once more.
    struct RemovedFrom {
        int32_t room_id = 0;
        int32_t unit_id = 0;
    };
    RemovedFrom removed_from;
    // The height the user last stood at in a room: Arcturus keeps one RoomUnit per user, so the first status in the next room shows
    // it as where they step from.
    double last_unit_z = 0;
    int32_t room_queue = 0;  // the locked room whose doorbell the user rang, until answered (Arcturus's roomQueueId)
    // Room chat's flood control (hotel/rooms/chat.hpp): messages lately, one forgotten every second; times flood muted since boot;
    // when the mute ends.
    int32_t chat_counter = 0;
    int32_t muted_count = 0;
    int64_t mute_end_s = 0;
};

}  // namespace hotel
