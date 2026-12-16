#include "hotel/users/profile.hpp"

#include <cstdint>
#include <cstdio>
#include <ctime>
#include <string>
#include <utility>
#include <vector>

#include "core/clock.hpp"
#include "hotel/common/dates.hpp"
#include "hotel/hotel.hpp"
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
    UserProfileComposer(const User& user, std::vector<ProfileGroup> groups, int32_t friends, bool is_friend, bool requested)
        : Composer(packets::out::USER_PROFILE),
          user_(user),
          groups_(std::move(groups)),
          registered_(dates::day_month_year(user.created_s)),
          friends_(friends),
          is_friend_(is_friend),
          requested_(requested),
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

}  // namespace

bool send_profile(Hotel& h, Connection& c, const User& user) {
    std::vector<ProfileGroup> groups;
    int32_t friends = 0;
    bool is_friend = false, requested = false;
    h.events.publish(h, ProfileShowing{user, *c.user, groups, friends, is_friend, requested});
    return send(c, UserProfileComposer{user, std::move(groups), friends, is_friend, requested});
}

bool on_get_profile(Hotel& h, Connection& c, Reader& r) {
    const int32_t id = r.i32();
    if (!r.ok()) return false;
    const User* user = h.users.find_by_id(id);
    if (!user) return true;
    return send_profile(h, c, *user);
}

bool on_get_user_tags(Hotel&, Connection& c, Reader& r) {
    const int32_t unit_id = r.i32();
    if (!r.ok()) return false;
    const RoomUnit* unit = c.user->room ? c.user->room->unit_by_id(unit_id) : nullptr;
    if (unit && unit->is_user()) send(c, UserTagsComposer{unit_id});
    return true;
}

}  // namespace hotel
