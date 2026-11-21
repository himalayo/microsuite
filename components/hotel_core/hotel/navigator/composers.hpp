// Outgoing packets of the navigator: its settings and lists, room categories, favourites, saved searches, search results.
#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>

#include "core/config.hpp"
#include "hotel/navigator/navigator.hpp"
#include "hotel/navigator/state.hpp"
#include "hotel/protocol/composer.hpp"
#include "hotel/protocol/packets.hpp"
#include "hotel/rooms/rooms.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

// [int32 limit][int32 n][int32 room id]*n
class FavoriteRoomsCountComposer : public Composer {
public:
    explicit FavoriteRoomsCountComposer(const User& usr) : Composer(packets::out::FAVORITE_ROOMS_COUNT), user_(usr) {}

protected:
    void body(Writer& w) const override {
        w.i32(core::MAX_FAVORITE_ROOMS).i32(int32_t(user_.favorite_rooms.size()));
        for (int32_t id : user_.favorite_rooms) w.i32(id);
    }

private:
    const User& user_;
};

// The navigator's saved searches. [int32 n] per search [int32 id][str code][str filter][str localization], localization empty.
class NavigatorSavedSearchesComposer : public Composer {
public:
    explicit NavigatorSavedSearchesComposer(std::span<const SavedSearch> searches)
        : Composer(packets::out::NAVIGATOR_SAVED_SEARCHES), searches_(searches) {}

protected:
    void body(Writer& w) const override {
        w.i32(int32_t(searches_.size()));
        for (const SavedSearch& s : searches_) w.i32(s.id).str(s.code).str(s.filter).str("");
    }

private:
    std::span<const SavedSearch> searches_;
};

// The navigator's views (Arcturus's NewNavigatorMetaDataComposer), each with no saved searches of its own.
class NewNavigatorMetaDataComposer : public Composer {
public:
    explicit NewNavigatorMetaDataComposer() : Composer(packets::out::NEW_NAVIGATOR_META_DATA) {}
protected:
    void body(Writer& w) const override {
        w.i32(4).str("official_view").i32(0).str("hotel_view").i32(0).str("roomads_view").i32(0).str("myworld_view").i32(0);
    }
};

// Where the navigator window goes (Arcturus's NewNavigatorSettingsComposer).
class NewNavigatorSettingsComposer : public Composer {
public:
    explicit NewNavigatorSettingsComposer(const NavigatorWindow& window)
        : Composer(packets::out::NEW_NAVIGATOR_SETTINGS), window_(window) {}
protected:
    void body(Writer& w) const override {
        w.i32(window_.x).i32(window_.y).i32(window_.width).i32(window_.height).boolean(window_.open_searches).i32(0);
    }
private:
    const NavigatorWindow& window_;
};

// Rooms lifted to the top of the navigator: none (Arcturus's NewNavigatorLiftedRoomsComposer).
class NewNavigatorLiftedRoomsComposer : public Composer {
public:
    NewNavigatorLiftedRoomsComposer() : Composer(packets::out::NEW_NAVIGATOR_LIFTED_ROOMS) {}
protected:
    void body(Writer& w) const override { w.i32(0); }
};

// The result lists shown collapsed: Arcturus's fixed list.
class NewNavigatorCollapsedCategoriesComposer : public Composer {
public:
    NewNavigatorCollapsedCategoriesComposer() : Composer(packets::out::NEW_NAVIGATOR_COLLAPSED_CATEGORIES) {}
protected:
    void body(Writer& w) const override {
        w.i32(int32_t(std::size(COLLAPSED_CATEGORIES)));
        for (const std::string_view code : COLLAPSED_CATEGORIES) w.str(code);
    }
};

// The room event categories (Arcturus's NewNavigatorEventCategoriesComposer).
class NewNavigatorEventCategoriesComposer : public Composer {
public:
    NewNavigatorEventCategoriesComposer() : Composer(packets::out::NEW_NAVIGATOR_EVENT_CATEGORIES) {}
protected:
    void body(Writer& w) const override {
        w.i32(int32_t(std::size(EVENT_CATEGORIES)));
        for (const EventCategory& e : EVENT_CATEGORIES) w.i32(e.id).str(e.caption).boolean(e.visible);
    }
};

// The room categories a user may pick (Arcturus's RoomCategoriesComposer): a caption that is a text key ("${...}") goes only as the
// category's key, any other also as its global key.
class RoomCategoriesComposer : public Composer {
public:
    explicit RoomCategoriesComposer(std::span<const RoomCategory> categories)
        : Composer(packets::out::ROOM_CATEGORIES), categories_(categories) {}
protected:
    void body(Writer& w) const override {
        w.i32(int32_t(categories_.size()));
        for (const RoomCategory& c : categories_) {
            w.i32(c.id).str(c.caption).boolean(true).boolean(false).str(c.caption);  // visible, not automatic
            w.str(c.caption.starts_with("${") ? std::string_view{} : c.caption).boolean(false);  // global key, not staff only
        }
    }
private:
    std::span<const RoomCategory> categories_;
};

// Whether the user may create another room, and how many they may have (Arcturus's CanCreateRoomComposer).
class CanCreateRoomComposer : public Composer {
public:
    CanCreateRoomComposer(int32_t count, int32_t max) : Composer(packets::out::CAN_CREATE_ROOM), count_(count), max_(max) {}
protected:
    void body(Writer& w) const override { w.i32(count_ >= max_ ? 1 : 0).i32(max_); }
private:
    int32_t count_;
    int32_t max_;
};

// The room just created (Arcturus's RoomCreatedComposer).
class RoomCreatedComposer : public Composer {
public:
    explicit RoomCreatedComposer(const Room& room) : Composer(packets::out::ROOM_CREATED), room_(room) {}
protected:
    void body(Writer& w) const override { w.i32(room_.id).str(room_.name); }
private:
    const Room& room_;
};

namespace detail {
// One room as the navigator lists it (Arcturus's Room.serialize). No room here is public, in a group or promoted, so the flags are
// always 8 (a guest room) and nothing follows them.
inline void write_room(Writer& w, const Room& r) {
    const User* owner = g_users.find_by_id(r.owner_id);
    w.i32(r.id).str(r.name).i32(r.owner_id).str(owner ? std::string_view{owner->username()} : "");
    w.i32(int32_t(r.state)).i32(r.user_count()).i32(r.users_max).str(r.description);
    w.i32(0).i32(r.score).i32(0).i32(r.category);
    w.i32(int32_t(r.tags.size()));
    for (const std::string& t : r.tags) w.str(t);
    w.i32(8);
}
}  // namespace detail

// The answer to a navigator search (Arcturus's NewNavigatorSearchResultsComposer).
class NewNavigatorSearchResultsComposer : public Composer {
public:
    NewNavigatorSearchResultsComposer(std::string_view view, std::string_view query, std::span<const NavigatorResultList> lists)
        : Composer(packets::out::NEW_NAVIGATOR_SEARCH_RESULTS), view_(view), query_(query), lists_(lists) {}
protected:
    void body(Writer& w) const override {
        w.str(view_).str(query_).i32(int32_t(lists_.size()));
        for (const NavigatorResultList& l : lists_) {
            w.str(l.code).str(l.query).i32(int32_t(l.action)).boolean(l.collapsed).i32(l.thumbnails ? 1 : 0);
            w.i32(int32_t(l.rooms.size()));
            for (const Room* r : l.rooms) detail::write_room(w, *r);
        }
    }
private:
    std::string_view view_;
    std::string_view query_;
    std::span<const NavigatorResultList> lists_;
};

}  // namespace hotel
