#include "hotel/rooms/listeners.hpp"

#include "core/clock.hpp"
#include "hotel/hotel.hpp"
#include "hotel/inventory/composers.hpp"
#include "hotel/rooms/chat.hpp"
#include "hotel/rooms/composers.hpp"
#include "hotel/rooms/entry.hpp"
#include "hotel/rooms/expressions.hpp"
#include "hotel/rooms/walking.hpp"
#include "hotel/users/composers.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

namespace {

using inventory::UserEffect;
using inventory::UserEffectComponent;

// RoomUserDataComposer's, for a user in no room: the id of the unit Arcturus makes every user at login, before any room.
constexpr int32_t NO_UNIT = 0;

// The user's unit in their room, or nullptr when they are in none.
RoomUnit* unit_of(User& u) { return u.room ? u.room->unit_of(u) : nullptr; }

// The unit wears the user's chosen effect for its time left (Arcturus's for ever), or none, and the room is told.
void wear_selected_effect(Room& room, RoomUnit& unit) {
    const int64_t now = core::now_us() / core::US_PER_S;
    const UserEffectComponent& effects = unit.user->inventory.effects;
    const int32_t selected = effects.selected();
    const UserEffect* e = selected > 0 ? effects.find(selected) : nullptr;
    if (!e) return give_effect(room, unit, 0, EFFECT_FOR_EVER, now);
    give_effect(room, unit, selected, UserEffectComponent::seconds_left(*e, now), now);
}

void on_logging_in(Hotel& h, const UserLoggingIn& e) {
    leave_room(h, e.user, false);  // the new client starts at the hotel view
    load_rooms_of(h, e.user);
}

void on_logged_out(Hotel& h, const UserLoggedOut& e) {
    leave_room(h, e.user, false);
    leave_banned_room(h, e.user);
    unload_rooms_of(h, e.user);
}

void on_effect_chosen(Hotel&, const EffectChosen& e) {
    if (RoomUnit* unit = unit_of(e.user)) wear_selected_effect(*e.user.room, *unit);
}

// RoomUserData to the user's room; with show_alone, to the user with no unit when they are in none.
void show_user_data(User& u, bool show_alone) {
    if (const RoomUnit* unit = unit_of(u)) return send_room(*u.room, RoomUserDataComposer{unit->id, u});
    if (show_alone) send_to(u, RoomUserDataComposer{NO_UNIT, u});
}

}  // namespace

void listen_rooms(Hotel& h) {
    listen_chat(h);
    listen_walking(h);
    h.events.listen<UserLoggingIn>(on_logging_in);
    h.events.listen<UserLoggedOut>(on_logged_out);
    h.events.listen<UserRemoving>(rooms_on_user_removing);
    h.events.listen<UserRenamed>(rooms_on_user_renamed);
    h.rooms.events.listen<UnitEntered>([](Hotel&, const UnitEntered& e) { wear_selected_effect(e.room, e.unit); });
    h.events.listen<EffectChosen>(on_effect_chosen);
    // Arcturus tells the room of new clothes, and only the room; a motto to the user too when in none.
    h.events.listen<LookSaved>([](Hotel&, const LookSaved& e) { show_user_data(e.user, false); });
    h.events.listen<MottoSaved>([](Hotel&, const MottoSaved& e) { show_user_data(e.user, true); });
    h.events.listen<AchievementLevelledUp>([](Hotel&, const AchievementLevelledUp& e) { show_user_data(e.user, false); });
    h.events.listen<BadgesWorn>([](Hotel&, const BadgesWorn& e) {
        const UserBadgesComposer worn{e.user.id, e.worn};
        if (e.user.room) send_room(*e.user.room, worn);
        else send_to(e.user, worn);
    });
}

}  // namespace hotel
