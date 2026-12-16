// The jukebox (Arcturus's InteractionJukeBox and TraxManager): a room's playlist of song disks, which those with rights fill from their
// inventories, and which plays when the jukebox is clicked, a disk after another, from the start again after the last. The songs are
// Arcturus's soundtracks, in Redis (soundtrack:<id>, scripts/load_furniture.py). A room has one jukebox: the first one in it, as
// Arcturus's TraxManager finds it; the playlist is the room's (Room::trax).
//
// Unlike Arcturus, a jukebox picked up gives its disks back to their owners: Arcturus keeps them out of everyone's inventory until
// that jukebox is put down again. A jukebox that goes with a removed room takes its disks with it, as Arcturus's does.
#include <algorithm>
#include <string>
#include <vector>

#include "core/clock.hpp"
#include "hotel/common/java.hpp"
#include "hotel/inventory/composers.hpp"
#include "hotel/items/interactions/common.hpp"
#include "hotel/items/interactions/interactions.hpp"
#include "hotel/common/record.hpp"
#include "hotel/users/achievements.hpp"
#include "hotel/users/composers.hpp"
#include "hotel/users/furniture.hpp"

namespace hotel::items {

namespace interactions {

namespace {

using core::resp::Reply;
using TraxDisk = Room::TraxDisk;

constexpr size_t NORMAL_JUKEBOX_LIMIT = 10, LARGE_JUKEBOX_LIMIT = 20;

int64_t now_s() { return core::now_us() / core::US_PER_S; }

class Jukebox : public Flagged {
public:
    Jukebox() : Flagged({.steps_on_click = false}) {}
    bool walkable(const RoomItem&) const override { return false; }
};

// InteractionMusicDisc's song: the seventh line of the extradata, when there is one; else 0.
int32_t disk_song(std::string_view extradata) {
    const auto lines = java::split(extradata, '\n');
    int32_t song = 0;
    if (lines.size() >= 7 && !lines[6].empty() && java::parse_int(lines[6], song)) return song;
    return 0;
}

// ---- composers ----

// [int32 total length][int32 n]([int32 disk][int32 song])*: Arcturus's JukeBoxPlayListComposer (the length in seconds).
class PlayListComposer : public Composer {
public:
    explicit PlayListComposer(const Room::Trax& t) : Composer(packets::out::JUKEBOX_PLAYLIST), t_(t) {}
protected:
    void body(Writer& w) const override {
        int32_t total = 0;
        for (const TraxDisk& d : t_.disks) total += d.length_s;
        w.i32(total).i32(int32_t(t_.disks.size()));
        for (const TraxDisk& d : t_.disks) w.i32(d.id).i32(d.song_id);
    }
private:
    const Room::Trax& t_;
};

struct MySong {
    int32_t item_id, song_id;
};

// [int32 n]([int32 disk][int32 song])*: the user's disks, Arcturus's JukeBoxMySongsComposer.
class MySongsComposer : public Composer {
public:
    explicit MySongsComposer(std::vector<MySong> songs) : Composer(packets::out::JUKEBOX_MY_SONGS), songs_(std::move(songs)) {}
protected:
    void body(Writer& w) const override {
        w.i32(int32_t(songs_.size()));
        for (const MySong& s : songs_) w.i32(s.item_id).i32(s.song_id);
    }
private:
    std::vector<MySong> songs_;
};

// [int32 song][int32 index][int32 song][int32 length][int32 ms played], all -1 when nothing plays: JukeBoxNowPlayingMessageComposer.
class NowPlayingComposer : public Composer {
public:
    NowPlayingComposer(const TraxDisk* disk, int32_t index, int32_t ms)
        : Composer(packets::out::JUKEBOX_NOW_PLAYING), disk_(disk), index_(index), ms_(ms) {}
protected:
    void body(Writer& w) const override {
        if (!disk_) {
            w.i32(-1).i32(-1).i32(-1).i32(-1).i32(-1);
            return;
        }
        w.i32(disk_->song_id).i32(index_).i32(disk_->song_id).i32(disk_->length_s).i32(ms_);
    }
private:
    const TraxDisk* disk_;
    int32_t index_, ms_;
};

struct Track {
    int32_t id = 0, length_s = 0;
    std::string code, name, author, data;
};

// [int32 n]([int32 id][str code][str name][str data][int32 length ms][str author])*: JukeBoxTrackDataComposer.
class TrackDataComposer : public Composer {
public:
    explicit TrackDataComposer(std::vector<Track> tracks) : Composer(packets::out::JUKEBOX_TRACK_DATA), tracks_(std::move(tracks)) {}
protected:
    void body(Writer& w) const override {
        w.i32(int32_t(tracks_.size()));
        for (const Track& t : tracks_) w.i32(t.id).str(t.code).str(t.name).str(t.data).i32(t.length_s * 1000).str(t.author);
    }
private:
    std::vector<Track> tracks_;
};

// [str code][int32 id]: JukeBoxTrackCodeComposer.
class TrackCodeComposer : public Composer {
public:
    TrackCodeComposer(std::string code, int32_t id) : Composer(packets::out::JUKEBOX_TRACK_CODE), code_(std::move(code)), id_(id) {}
protected:
    void body(Writer& w) const override { w.str(code_).i32(id_); }
private:
    std::string code_;
    int32_t id_;
};

// The track of an HGETALL soundtrack:<id> reply; false when there is none.
bool track_of(const Reply& r, int32_t id, Track& t) {
    if (r.items.empty()) return false;
    t.id = id;
    for (size_t i = 0; i + 1 < r.items.size(); i += 2) {
        const std::string_view k = r.items[i].str, v = r.items[i + 1].str;
        if (k == "code") t.code = v;
        else if (k == "name") t.name = v;
        else if (k == "author") t.author = v;
        else if (k == "track") t.data = v;
        else if (k == "length") java::parse_int(v, t.length_s);
    }
    return true;
}

// ---- the room's jukebox ----

RoomItem* first_jukebox(Room& room) {
    for (RoomItem& item : room.items)
        if (is(item, jukebox())) return &item;
    return nullptr;
}

// The room's jukebox (Arcturus's TraxManager.jukeBox): the one its playlist is in, else the first in it, which takes the playlist
// over; nullptr when it has none.
RoomItem* jukebox_of(Hotel& h, Room& room) {
    if (room.trax.jukebox_id) {
        if (RoomItem* j = find_item(room, room.trax.jukebox_id); j && is(*j, jukebox())) return j;
    }
    RoomItem* j = first_jukebox(room);
    if (j && room.trax.jukebox_id != j->id) {
        room.trax.jukebox_id = j->id;
        h.rooms.changed(room);
    }
    return j;
}

size_t songs_limit(const RoomItem& jukebox) {
    return jukebox.definition->name() == "jukebox_big" ? LARGE_JUKEBOX_LIMIT : NORMAL_JUKEBOX_LIMIT;
}

void set_state(Room& room, RoomItem& jukebox, std::string_view state) {
    jukebox.extradata = std::string(state);
    update_item(room, jukebox);
}

// TraxManager.stop: the starter's MusicPlayer minutes, then nothing plays.
void stop(Hotel& h, Room& room, RoomItem* jukebox) {
    Room::Trax& t = room.trax;
    if (t.starter_id && t.cycle_started_s > 0)
        if (User* starter = h.users.find_by_id(t.starter_id); starter && starter->online())
            progress_achievement_named(h, *starter, "MusicPlayer", int32_t((now_s() - t.cycle_started_s) / 60));
    t.playing = -1;
    t.started_s = t.cycle_started_s = 0;
    t.starter_id = 0;
    if (jukebox) set_state(room, *jukebox, "0");
    send_room(room, NowPlayingComposer{nullptr, -1, 0});
}

// TraxManager.play: the disk at index (from the start, past the end), started by starter when given.
void play(Hotel& h, Room& room, RoomItem& jukebox, size_t index, User* starter = nullptr) {
    Room::Trax& t = room.trax;
    if (t.playing < 0) set_state(room, jukebox, "1");
    if (t.disks.empty()) return stop(h, room, &jukebox);
    index %= t.disks.size();
    t.playing = int32_t(index);
    t.started_s = now_s();
    if (starter) {
        t.starter_id = starter->id;
        t.cycle_started_s = t.started_s;
    }
    send_room(room, NowPlayingComposer{&t.disks[index], t.playing, 0});
}

// The disk back to its owner's inventory, told when online; gone when its owner is, or their inventory is full.
void give_back(Hotel& h, const TraxDisk& d) {
    User* owner = h.users.find_by_id(d.owner_id);
    if (!owner || !owner->inventory.items.restore({d.id, d.definition_id, d.extradata, d.limited_number, d.limited_stack})) {
        LOGW("items", "song disk %ld lost: user %ld is gone, or their inventory full", long(d.id), long(d.owner_id));
        return;
    }
    owner->mark_saved();
    const int32_t ids[] = {d.id};
    notify_new_items(*owner, ids);
}

// TraxManager.myList: the user's song disks, by their definitions; then done.
void my_songs(Hotel& h, User& u, std::function<void(User&, std::vector<MySong>)> done) {
    std::vector<int32_t> defs;
    for (const inventory::Item& i : u.inventory.items.items())
        if (std::ranges::find(defs, i.definition_id) == defs.end()) defs.push_back(i.definition_id);
    const bool queued = h.item_definitions.fetch(defs, [&h, user_id = u.id, defs, done](bool, std::vector<Definition>& found) {
        User* u = h.users.find_by_id(user_id);
        if (!u) return;
        std::vector<MySong> songs;
        for (const inventory::Item& i : u->inventory.items.items()) {
            const auto at = std::ranges::find(defs, i.definition_id);
            if (at == defs.end() || size_t(at - defs.begin()) >= found.size()) continue;
            const Definition& d = found[size_t(at - defs.begin())];
            if (d && d->interaction() == "musicdisc") songs.push_back({i.id, disk_song(i.extradata)});
        }
        done(*u, std::move(songs));
    });
    if (!queued) done(u, {});
}

// sendUpdatedSongList: everyone in the room their disks.
void send_songs_to_room(Hotel& h, Room& room) {
    for (const RoomUnit& unit : room.units) {
        if (User* u = unit.user) my_songs(h, *u, [](User& u, std::vector<MySong> songs) { send_to(u, MySongsComposer{std::move(songs)}); });
    }
}

void on_ticked(Hotel& h, const RoomTicked& e) {
    Room::Trax& t = e.room.trax;
    if (t.playing < 0) return;
    RoomItem* j = jukebox_of(h, e.room);
    if (!j) return;
    int64_t total = 0;
    for (const TraxDisk& d : t.disks) total += d.length_s;
    const int64_t now = now_s();
    if (now - t.started_s >= total) play(h, e.room, *j, 0);
    if (t.playing >= 0 && size_t(t.playing) < t.disks.size() && now >= t.started_s + t.disks[size_t(t.playing)].length_s)
        play(h, e.room, *j, size_t(t.playing) + 1);
}

// Clicked (state 0): plays from the start, or stops.
void on_clicked(Hotel& h, const FurnitureClicked& e) {
    if (!is(e.item, jukebox()) || e.state != 0 || jukebox_of(h, e.room) != &e.item) return;
    if (e.room.trax.playing >= 0) stop(h, e.room, &e.item);
    else play(h, e.room, e.item, 0, &e.user);
}

// Put down: the room's jukebox when it has none (addTraxOnRoom), shown playing when the room's music plays.
void on_placed(Hotel& h, const FurniturePlaced& e) {
    if (!is(e.item, jukebox())) return;
    if (jukebox_of(h, e.room) != &e.item) return;
    if (e.room.trax.playing >= 0) e.item.extradata = "1";
}

// Picked up: the music stops, and the disks go back to their owners (see above).
void on_picking_up(Hotel& h, const FurniturePickingUp& e) {
    if (!is(e.item, jukebox()) || e.room.trax.jukebox_id != e.item.id) return;
    stop(h, e.room, &e.item);
    std::vector<TraxDisk> disks = std::move(e.room.trax.disks);
    e.room.trax = {};
    h.rooms.changed(e.room);
    for (const TraxDisk& d : disks) give_back(h, d);
}

// The room empties: the music stops, nobody told.
void on_unloading(Hotel& h, const RoomItemsUnloading& e) {
    Room::Trax& t = e.room.trax;
    if (t.playing < 0) return;
    t.playing = -1;
    t.started_s = t.cycle_started_s = 0;
    t.starter_id = 0;
    for (RoomItem& item : e.room.items)
        if (is(item, jukebox()) && item.extradata != "0") item.extradata = "0", h.rooms.changed(e.room);
}

void on_saving(Hotel&, const RoomSaving& e) {
    using namespace record;
    const Room::Trax& t = e.room.trax;
    if (!t.jukebox_id && t.disks.empty()) return;
    cJSON* o = cJSON_CreateObject();
    add(o, "jukebox", t.jukebox_id);
    cJSON* list = cJSON_CreateArray();
    for (const TraxDisk& d : t.disks) {
        cJSON* x = cJSON_CreateObject();
        add(x, "id", d.id);
        add(x, "owner", d.owner_id);
        add(x, "definition", d.definition_id);
        add(x, "extradata", d.extradata);
        if (d.limited_number) add(x, "limited_number", d.limited_number), add(x, "limited_stack", d.limited_stack);
        add(x, "song", d.song_id);
        add(x, "length", d.length_s);
        cJSON_AddItemToArray(list, x);
    }
    cJSON_AddItemToObject(o, "disks", list);
    cJSON_AddItemToObject(e.record, "trax", o);
}

void on_loading(Hotel&, const RoomLoading& e) {
    using namespace record;
    Room::Trax& t = e.room.trax;
    t = {};
    const cJSON* o = item(e.record, "trax");
    if (!cJSON_IsObject(o)) return;
    t.jukebox_id = int32(o, "jukebox", 0);
    const cJSON* x = nullptr;
    cJSON_ArrayForEach(x, item(o, "disks")) {
        TraxDisk d{.id = int32(x, "id", 0), .owner_id = int32(x, "owner", 0), .definition_id = int32(x, "definition", 0),
                   .extradata = string(x, "extradata", "0"), .limited_number = int32(x, "limited_number", 0),
                   .limited_stack = int32(x, "limited_stack", 0), .song_id = int32(x, "song", 0), .length_s = int32(x, "length", 0)};
        if (d.id <= 0 || d.id == INT32_MAX || d.definition_id <= 0 || t.disks.size() >= LARGE_JUKEBOX_LIMIT) continue;
        inventory::ItemsComponent::reserve_id(d.id);
        t.disks.push_back(std::move(d));
    }
}

}  // namespace

const Interaction& jukebox() {
    static const Jukebox j;
    return j;
}

void listen_jukebox(RoomEvents& events) {
    events.listen<RoomTicked>(on_ticked);
    events.listen<FurnitureClicked>(on_clicked);
    events.listen<FurniturePlaced>(on_placed);
    events.listen<FurniturePickingUp>(on_picking_up);
    events.listen<RoomItemsUnloading>(on_unloading);
    events.listen<RoomSaving>(on_saving);
    events.listen<RoomLoading>(on_loading);
}

}  // namespace interactions

using namespace interactions;

bool on_jukebox_playlist(Hotel& h, Connection& c, Reader&) {
    User& u = *c.user;
    if (!u.room) return true;
    Room& room = *u.room;
    my_songs(h, u, [&h, room_id = room.id](User& u, std::vector<MySong> songs) {
        if (!u.room || u.room->id != room_id) return;
        Room& room = *u.room;
        send_to(u, PlayListComposer{room.trax});
        send_to(u, MySongsComposer{std::move(songs)});
        const Room::Trax& t = room.trax;
        if (t.playing >= 0 && size_t(t.playing) < t.disks.size())
            send_to(u, NowPlayingComposer{&t.disks[size_t(t.playing)], t.playing, int32_t(1000 * (now_s() - t.started_s))});
        else
            send_to(u, NowPlayingComposer{nullptr, -1, 0});
    });
    return true;
}

bool on_jukebox_song_info(Hotel& h, Connection& c, Reader& r) {
    const int32_t n = r.i32();
    std::vector<int32_t> ids;
    for (int32_t i = 0; i < n && i < 100 && r.ok(); i++) ids.push_back(r.i32());
    if (!r.ok()) return false;
    std::vector<core::redis::Command> commands;
    for (int32_t id : ids) commands.push_back({"HGETALL", "soundtrack:" + std::to_string(id)});
    if (commands.empty()) return send(c, TrackDataComposer{{}}), true;
    query_for(h, *c.user, std::move(commands), [ids](Hotel&, User& u, core::redis::Result& res) {
        std::vector<Track> tracks;
        for (size_t i = 0; res.ok && i < ids.size() && i < res.replies.size(); i++)
            if (Track t; track_of(res.replies[i], ids[i], t)) tracks.push_back(std::move(t));
        send_to(u, TrackDataComposer{std::move(tracks)});
    });
    return true;
}

bool on_jukebox_song_id(Hotel& h, Connection& c, Reader& r) {
    std::string code(r.str());
    if (!r.ok()) return false;
    query_for(h, *c.user, {{"HGET", "soundtrack:by_code", code}}, [code](Hotel&, User& u, core::redis::Result& res) {
        int32_t id = 0;
        if (!res.ok || !res.replies[0].is_bulk() || !java::parse_int(res.replies[0].str, id)) return;
        send_to(u, TrackCodeComposer{code, id});
    });
    return true;
}

bool on_jukebox_add_disk(Hotel& h, Connection& c, Reader& r) {
    User& u = *c.user;
    if (!u.room || !has_rights(*u.room, u)) return true;
    const int32_t item_id = r.i32();
    r.i32();  // the slot: the disk goes last, as Arcturus puts it
    if (!r.ok()) return false;
    const inventory::Item* item = u.inventory.items.find(item_id);
    if (!item) return true;
    const int32_t room_id = u.room->id, disk_id = item->id;
    with_definition(h, u, item->definition_id, "song disk", [&h, user_id = u.id, room_id, disk_id](const Definition& d) {
        User* u = h.users.find_by_id(user_id);
        if (!u || !u->room || u->room->id != room_id || d->interaction() != "musicdisc") return;
        const inventory::Item* item = u->inventory.items.find(disk_id);
        if (!item) return;
        const int32_t song = disk_song(item->extradata);
        query_for(h, *u, {{"HGET", "soundtrack:" + std::to_string(song), "length"}},
                  [room_id, disk_id, song](Hotel& h, User& u, core::redis::Result& res) {
            if (!u.room || u.room->id != room_id) return;
            Room& room = *u.room;
            RoomItem* j = jukebox_of(h, room);
            if (!j) return;
            if (room.trax.disks.size() + 1 > songs_limit(*j)) {
                send_to(u, BubbleAlertComposer{"${playlist.editor.alert.playlist.full.title}", "${playlist.editor.alert.playlist.full}"});
                return;
            }
            int32_t length = 0;
            const inventory::Item* item = u.inventory.items.find(disk_id);
            if (item && res.ok && res.replies[0].is_bulk() && java::parse_int(res.replies[0].str, length)) {
                const int32_t shown = item->from_gift ? -item->id : item->id;
                room.trax.disks.push_back({.id = item->id, .owner_id = u.id, .definition_id = item->definition_id,
                                           .extradata = item->extradata, .limited_number = item->limited_number,
                                           .limited_stack = item->limited_stack, .song_id = song, .length_s = length});
                h.rooms.changed(room);
                send_room(room, PlayListComposer{room.trax});
                u.inventory.items.remove(disk_id);
                send_to(u, InventoryItemRemovedComposer{shown});
            }
            send_songs_to_room(h, room);
        });
    });
    return true;
}

bool on_jukebox_remove_disk(Hotel& h, Connection& c, Reader& r) {
    const int32_t index = r.i32();
    if (!r.ok()) return false;
    User& u = *c.user;
    if (!u.room || !has_rights(*u.room, u)) return true;  // Arcturus lets anyone in the room take any disk out
    Room& room = *u.room;
    Room::Trax& t = room.trax;
    if (index < 0 || size_t(index) >= t.disks.size()) return true;
    RoomItem* j = jukebox_of(h, room);
    const TraxDisk disk = t.disks[size_t(index)];
    t.disks.erase(t.disks.begin() + index);
    h.rooms.changed(room);
    if (t.playing == index && j) play(h, room, *j, size_t(t.playing));
    else if (t.playing > index) t.playing--;
    send_room(room, PlayListComposer{t});
    give_back(h, disk);
    send_songs_to_room(h, room);
    return true;
}

}  // namespace hotel::items
