// Interactions that differ from the ordinary item only in what the room asks of them, beyond what Flagged's flags say
// (hotel/items/interaction.cpp has those).
#include <charconv>
#include <string_view>
#include <system_error>

#include "hotel/items/interactions/interactions.hpp"
#include "hotel/rooms/rooms.hpp"

namespace hotel::items::interactions {

namespace {

// Song disks (InteractionMusicDisc): the floor data gives the song, the last line of the extradata, in place of the usual int.
class SongDisk : public Flagged {
public:
    SongDisk() : Flagged({.steps_on_click = false}) {}
    int32_t floor_extra(const RoomItem& item, bool) const override {
        const std::string_view data = item.extradata;
        const size_t nl = data.rfind('\n');
        const std::string_view last = nl == std::string_view::npos ? data : data.substr(nl + 1);
        int32_t id = 0;
        const auto [end, ec] = std::from_chars(last.data(), last.data() + last.size(), id);
        return ec == std::errc{} && end == last.data() + last.size() ? id : 0;
    }
};

}  // namespace

const Interaction& song_disk() {
    static const SongDisk s;
    return s;
}

}  // namespace hotel::items::interactions
