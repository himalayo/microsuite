// What a gift holds (Arcturus's InteractionGift): the items wrapped in it, its wrapping, the card and who sent it. All of it is the gift
// item's extradata, so it goes wherever the gift goes (an inventory, a room, a trade, a save) with nothing else to follow it; the
// client never sees that data as it is, only the gift's map (hotel/items/interactions/gift.cpp).
//
// The wrapped items have their ids from the purchase, as Arcturus makes them then: taken from the hotel's one sequence (whose next id
// is saved), they are free for the items when they come out.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace hotel::items {

inline constexpr size_t GIFT_MESSAGE_MAX = 300;  // hotel.gifts.length.max

struct WrappedItem {
    int32_t id = 0;
    int32_t definition_id = 0;
    std::string extradata;
    int32_t limited_number = 0, limited_stack = 0;
};

struct Gift {
    int32_t color = 0, ribbon = 0;  // GiftConfigurationComposer's box and ribbon types
    bool show_sender = false;
    std::string message, sender, look;
    std::vector<WrappedItem> items;
    bool exploded = false;  // a present_wrap being opened: its state is 1 until it goes
    int32_t opener_id = 0;  // who it opens for, while it is being opened (its items already out of it)

    // The int the room and the inventory write for a gift where other items write 1: Arcturus's colour * 1000 + ribbon.
    int32_t wrapping() const { return color * 1000 + ribbon; }

    std::string to_extradata() const;
    // Any extradata: what is not a gift's is an empty one, as Arcturus reads an extradata it cannot parse.
    static Gift from_extradata(std::string_view extradata);
};

}  // namespace hotel::items
