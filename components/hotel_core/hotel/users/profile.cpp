#include "hotel/users/profile.hpp"

#include <array>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <string>
#include <utility>
#include <vector>

#include "core/clock.hpp"
#include "hotel/common/dates.hpp"
#include "hotel/hotel.hpp"
#include "hotel/messenger/friend_graph.hpp"
#include "hotel/protocol/codec.hpp"
#include "hotel/protocol/composer.hpp"
#include "hotel/protocol/packets.hpp"
#include "hotel/rooms/rooms.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

namespace {

// A user's tags (Arcturus's RoomUserTagsComposer): the one every user has here.
class UserTagsComposer : public Composer {
public:
    explicit UserTagsComposer(int32_t unit_id) : Composer(packets::out::USER_TAGS), unit_(unit_id) {}
protected:
    void body(Writer& w) const override { w.i32(unit_).i32(1).str("Arcturus Emulator"); }
private:
    int32_t unit_;
};

int64_t now_s() { return core::now_us() / core::US_PER_S; }

// [int32 id][str username][str look][str motto][str registered][int32 achievement score][int32 friends][bool friend of the viewer]
// [bool friend request from the viewer][bool online][int32 groups]([int32 id][str name][str badge][str colour][str colour]
// [bool favourite][int32 owner][bool owned])*[int32 seconds since last online][bool open profile: true]
class UserProfileComposer : public Composer {
public:
    UserProfileComposer(const User& user, const User& viewer, const FriendGraph& friends, std::vector<ProfileGroup> groups)
        : Composer(packets::out::USER_PROFILE),
          user_(user),
          groups_(std::move(groups)),
          registered_(dates::day_month_year(user.created_s)),
          friends_(int32_t(friends.friend_count(user.id))),
          is_friend_(friends.are_friends(viewer.id, user.id)),
          requested_(friends.has_request(viewer.id, user.id)),
          last_online_(int32_t(now_s() - user.last_online_s)) {}

protected:
    void body(Writer& w) const override {
        w.i32(user_.id).str(user_.username()).str(user_.look()).str(user_.motto()).str(registered_);
        w.i32(user_.achievement_score()).i32(friends_).boolean(is_friend_).boolean(requested_).boolean(user_.online());
        w.i32(int32_t(groups_.size()));
        for (const ProfileGroup& g : groups_) {
            w.i32(g.id).str(g.name).str(g.badge).str(g.colour_one).str(g.colour_two).boolean(g.favourite).i32(g.owner_id);
            w.boolean(g.owned);
        }
        w.i32(last_online_).boolean(true);
    }

private:
    const User& user_;
    std::vector<ProfileGroup> groups_;
    std::string registered_;
    int32_t friends_;
    bool is_friend_, requested_;
    int32_t last_online_;
};

// [int32 user id][int32 relations][int32 relation][int32 friends][int32 friend id][str username][str look]...: for heart, smile
// and bobba in turn, those with any friends, each shown with the first of them. (Arcturus picks one at random.)
class RelationshipsComposer : public Composer {
public:
    RelationshipsComposer(const User& user, const FriendGraph& friends) : Composer(packets::out::RELATIONSHIPS), user_(user) {
        for (const auto f : friends.friends_of(user.id)) {
            const int r = int(f.relation());
            if (r < 1 || r > 3) continue;
            Shown& s = shown_[r - 1];
            if (s.count++ == 0) s.first = &f.user();
        }
    }

protected:
    void body(Writer& w) const override {
        int32_t n = 0;
        for (const Shown& s : shown_) n += s.count > 0;
        w.i32(user_.id).i32(n);
        for (size_t i = 0; i < shown_.size(); i++) {
            const Shown& s = shown_[i];
            if (s.count == 0) continue;
            w.i32(int32_t(i + 1)).i32(s.count).i32(s.first->id).str(s.first->username()).str(s.first->look());
        }
    }

private:
    struct Shown {
        int32_t count = 0;
        const User* first = nullptr;
    };
    const User& user_;
    std::array<Shown, 3> shown_{};
};

}  // namespace

bool send_profile(Hotel& h, Connection& c, const User& user) {
    std::vector<ProfileGroup> groups;
    h.events.publish(h, ProfileShowing{user, groups});
    return send(c, UserProfileComposer{user, *c.user, h.friends, std::move(groups)});
}

bool on_get_profile(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    if (!r.ok()) return false;
    const User* user = h.users.find_by_id(id);
    if (!user) return true;
    return send_profile(h, c, *user);
}

bool on_get_relationships(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    if (!r.ok()) return false;
    const User* user = h.users.find_by_id(id);
    if (!user) return true;
    return send(c, RelationshipsComposer{*user, h.friends});
}

bool on_get_user_tags(Hotel&, Connection& c, Reader& r) {
    const int32_t unit_id = r.i32();
    if (!r.ok()) return false;
    const RoomUnit* unit = c.user->room ? c.user->room->unit_by_id(unit_id) : nullptr;
    if (unit && unit->is_user()) send(c, UserTagsComposer{unit_id});
    return true;
}

}  // namespace hotel
