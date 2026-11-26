// How a user looks to others: their clothes and motto, as Arcturus's UserSaveLookEvent and SaveMottoEvent. Kept with the user
// (set_look, set_motto), and shown to the room they are in.
#pragma once

#include <cstddef>

namespace hotel {

struct Hotel;
struct Connection;
class Reader;

constexpr size_t MAX_LOOK = 256;     // users.look's varchar(256)
constexpr size_t MAX_MOTTO = 38;     // Arcturus's motto.max_length, in characters

// [str gender][str look]: UpdateLook to the user, RoomUserData to their room, and LookSaved. Ignored when the gender is not "M" or
// "F" (Arcturus's HabboGender.valueOf throws) or the look is longer than MAX_LOOK. Arcturus checks the look against the
// clothing only when hotel.users.clothingvalidation.onchangelooks is set, which it is not by default; nor is it here.
bool on_save_look(Hotel& h, Connection& c, Reader& r);
// [str motto]: kept unless longer than MAX_MOTTO; either way RoomUserData to the user's room (or the user, in none) and MottoSaved.
// Arcturus's hotel word filter is not applied: there is none here.
bool on_save_motto(Hotel& h, Connection& c, Reader& r);

}  // namespace hotel
