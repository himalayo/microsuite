// Video TVs (Arcturus's InteractionYoutubeTV and its youtube events), as they are with no playlist: Arcturus fills its playlists
// (youtube_playlists) from YouTube's API, which the board cannot reach, so none is ever there. A TV shows no thumbnail; asking for its
// playlists is a ConnectionError (1000), as Arcturus's for an item with none; choosing a playlist, or playing, pausing and skipping,
// does nothing, as there is no playlist to choose or play.
#include <cstdint>

#include "hotel/forums/composers.hpp"
#include "hotel/items/interactions/common.hpp"
#include "hotel/items/interactions/interactions.hpp"
#include "hotel/rooms/furniture.hpp"

namespace hotel::items {

namespace interactions {

namespace {

class YoutubeTV : public Flagged {
public:
    YoutubeTV() : Flagged({.steps_on_click = false}) {}
    // A map: THUMBNAIL_URL, the playing video's (none here).
    void write_data(Writer& w, std::string_view, int32_t limited) const override {
        w.i32(1 + limited).i32(1).str("THUMBNAIL_URL").str("");
    }
};

}  // namespace

const Interaction& youtube_tv() {
    static const YoutubeTV tv;
    return tv;
}

}  // namespace interactions

bool on_youtube_playlists(Hotel&, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    if (!r.ok()) return false;
    User& u = *c.user;
    if (!u.room) return true;
    const RoomItem* item = find_item(*u.room, id);
    if (item && interactions::is(*item, interactions::youtube_tv())) send(c, ConnectionErrorComposer{1000});
    return true;
}

}  // namespace hotel::items
