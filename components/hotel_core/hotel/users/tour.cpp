#include "hotel/users/tour.hpp"

#include <array>
#include <string>
#include <string_view>

#include "hotel/hotel.hpp"
#include "hotel/rooms/composers.hpp"
#include "hotel/rooms/entry.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

namespace {

struct Step {
    std::string_view button;  // the client's name for what the bubble points at
    std::string_view text;    // the base data's nux.step.<n>
};

constexpr std::array<Step, 11> STEPS = {{
    {"BOTTOM_BAR_RECEPTION", "This is the reception button, it will take you to the hotelview."},
    {"BOTTOM_BAR_NAVIGATOR", "This is the navigator button, from here you can visit other rooms."},
    {"CHAT_INPUT", "To talk, just enter your message here."},
    {"CHAT_HISTORY_BUTTON", "The chat history window lets you read back your previous conversations."},
    {"MEMENU_CLOTHES", "If you want to change your looks, you can use the wardrobe."},
    {"BOTTOM_BAR_CATALOGUE", "In the catalog you can purchase furniture to decorate your own room."},
    {"CREDITS_BUTTON", "Furniture can be bought with a combination of credits..."},
    {"DUCKETS_BUTTON", "...duckets,"},
    {"DIAMONDS_BUTTON", "or diamonds."},
    {"FRIENDS_BAR_ALL_FRIENDS", "All your friends are located down here."},
    {"BOTTOM_BAR_NAVIGATOR", "Lets have some fun and start exploring the hotel!"},
}};

}  // namespace

void show_next_tour_step(User& u) {
    if (!u.nux) {
        u.nux = true;
        u.mark_saved();
    }
    const size_t step = size_t(u.nux_step++);  // from 1
    if (step >= 1 && step <= STEPS.size()) {
        const Step& s = STEPS[step - 1];
        send_to(u, InClientLinkComposer{"helpBubble/add/" + std::string(s.button) + "/" + std::string(s.text)});
    } else if (u.nux_reward) {
        send_to(u, InClientLinkComposer{"nux/lobbyoffer/show"});
    }
}

bool on_tour_proceed(Hotel&, Connection& c, Reader&) {
    show_next_tour_step(*c.user);
    return true;
}

void listen_tour(Hotel& h) {
    h.events.listen<UserLoggedIn>([](Hotel&, const UserLoggedIn& e) {
        e.user.nux_step = 1;
        e.user.nux_reward = e.user.nux;
    });
    // The tour begins the first time a user enters a room of their own. (There are no public rooms here, which begin it too.)
    h.rooms.events.listen<RoomEntered>([](Hotel&, const RoomEntered& e) {
        if (!e.user.nux && is_room_owner(e.room, e.user)) show_next_tour_step(e.user);
    });
}

}  // namespace hotel
