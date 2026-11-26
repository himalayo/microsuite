// Outgoing packets for groups, as Arcturus's guild composers write them.
#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "hotel/common/dates.hpp"
#include "hotel/groups/group.hpp"
#include "hotel/protocol/composer.hpp"
#include "hotel/protocol/packets.hpp"

namespace hotel {

// Arcturus's GuildMembershipStatus, as GroupInformation shows the viewer's.
constexpr int32_t membership_status(const GroupMember* m) {
    if (!m) return 0;
    return m->rank == GroupRank::Requested ? 2 : 1;
}

// GroupInformation (Arcturus's GuildInfoComposer), to one viewer. Owners and admins see the requests to join, and both flags.
class GroupInformationComposer : public Composer {
public:
    GroupInformationComposer(const Group& g, int32_t viewer_id, bool favourite, std::string_view owner_name, std::string_view room_name,
                             bool new_window)
        : Composer(packets::out::GROUP_INFORMATION),
          g_(g),
          viewer_(viewer_id),
          favourite_(favourite),
          owner_name_(owner_name),
          room_name_(room_name),
          new_window_(new_window) {}

protected:
    void body(Writer& w) const override {
        const bool admin = g_.has_admin(viewer_);
        w.i32(g_.id).boolean(true).i32(int32_t(g_.state)).str(g_.name).str(g_.description).str(g_.badge).i32(g_.room_id);
        w.str(room_name_).i32(membership_status(g_.member(viewer_))).i32(g_.member_count()).boolean(favourite_);
        w.str(dates::day_month_year(g_.created_s));
        // Arcturus's "is owner" and "is admin" are both true for any admin, the owner included.
        w.boolean(admin).boolean(admin).str(owner_name_).boolean(new_window_).boolean(g_.rights);
        // Arcturus adds whether it has a forum, which Nitro does not read.
        w.i32(admin ? g_.request_count() : 0);
    }

private:
    const Group& g_;
    int32_t viewer_;
    bool favourite_;
    std::string_view owner_name_, room_name_;
    bool new_window_;
};

// One member as the members list and its updates show them.
struct GroupMemberShown {
    GroupRank rank = GroupRank::Member;
    int32_t user_id = 0;
    std::string username, look;
    int64_t since_s = 0;
};

// GroupMembers (Arcturus's GuildMembersComposer): one page of a filtered list. level: 0 everyone in it, 1 admins, 2 requests.
class GroupMembersComposer : public Composer {
public:
    GroupMembersComposer(const Group& g, std::vector<GroupMemberShown> page, int32_t total, bool admin, int32_t page_number,
                         int32_t level, std::string_view query)
        : Composer(packets::out::GROUP_MEMBERS),
          g_(g),
          page_(std::move(page)),
          total_(total),
          admin_(admin),
          page_number_(page_number),
          level_(level),
          query_(query) {}

protected:
    void body(Writer& w) const override {
        w.i32(g_.id).str(g_.name).i32(g_.room_id).str(g_.badge).i32(total_).i32(int32_t(page_.size()));
        for (const GroupMemberShown& m : page_) {
            w.i32(int32_t(m.rank)).i32(m.user_id).str(m.username).str(m.look);
            w.str(m.rank != GroupRank::Requested ? dates::calendar_date(m.since_s) : "");
        }
        w.boolean(admin_).i32(GROUP_MEMBERS_PAGE).i32(page_number_).i32(level_).str(query_);
    }

private:
    const Group& g_;
    std::vector<GroupMemberShown> page_;
    int32_t total_;
    bool admin_;
    int32_t page_number_, level_;
    std::string query_;
};

// GroupMemberUpdate (Arcturus's GuildMemberUpdateComposer): one member's rank changed. When they joined, as Unix seconds, for
// anyone but the owner.
class GroupMemberUpdateComposer : public Composer {
public:
    GroupMemberUpdateComposer(int32_t group_id, GroupMemberShown m)
        : Composer(packets::out::GROUP_MEMBER_UPDATE), group_(group_id), m_(std::move(m)) {}

protected:
    void body(Writer& w) const override {
        w.i32(group_).i32(int32_t(m_.rank)).i32(m_.user_id).str(m_.username).str(m_.look);
        w.str(m_.rank != GroupRank::Owner ? std::to_string(dates::unix_s(m_.since_s)) : "");
    }

private:
    int32_t group_;
    GroupMemberShown m_;
};

// One of a user's groups, as the list of them shows it: colours by value.
struct GroupListed {
    const Group* group = nullptr;
    std::string_view colour_one, colour_two;
    bool favourite = false;
};

// GuildMemberships (Arcturus's GuildListComposer): the groups one is in.
class GuildMembershipsComposer : public Composer {
public:
    explicit GuildMembershipsComposer(std::vector<GroupListed> groups)
        : Composer(packets::out::GUILD_MEMBERSHIPS), groups_(std::move(groups)) {}

protected:
    void body(Writer& w) const override {
        w.i32(int32_t(groups_.size()));
        for (const GroupListed& l : groups_) {
            const Group& g = *l.group;
            w.i32(g.id).str(g.name).str(g.badge).str(l.colour_one).str(l.colour_two).boolean(l.favourite).i32(g.owner_id);
            w.boolean(g.forum);
        }
    }

private:
    std::vector<GroupListed> groups_;
};

// The badge as the editor takes it back (Arcturus's GuildManageComposer): up to 5 parts of [part][colour][position], as many as the
// badge code has, the rest 0. A part is 6 digits (3 of part, 2 of colour, 1 of position) or 5 (2 of part), as older codes are.
struct BadgePart {
    int32_t part = 0, colour = 0, position = 0;
};
inline std::vector<BadgePart> badge_parts(std::string_view badge) {
    auto number = [](std::string_view s) -> int32_t {
        int32_t n = 0;
        for (char c : s) {
            if (c < '0' || c > '9') return 0;
            n = n * 10 + (c - '0');
        }
        return n;
    };
    std::vector<BadgePart> parts;
    size_t at = 0;
    while (at < badge.size() && parts.size() < 5) {
        if (badge[at] == 'b' || badge[at] == 's') at++;
        const size_t next = badge.find_first_of("bs", at);
        const std::string_view s = badge.substr(at, next == std::string_view::npos ? std::string_view::npos : next - at);
        at = next == std::string_view::npos ? badge.size() : next;
        if (s.empty()) continue;
        if (s.size() >= 6) parts.push_back({number(s.substr(0, 3)), number(s.substr(3, 2)), number(s.substr(5, 1))});
        else parts.push_back({number(s.substr(0, 2)), number(s.substr(2, 2)), s.size() < 5 ? 0 : number(s.substr(4, 1))});
    }
    return parts;
}

// GroupSettings (Arcturus's GuildManageComposer): the group for its owner to change.
class GroupSettingsComposer : public Composer {
public:
    GroupSettingsComposer(const Group& g, std::string_view room_name)
        : Composer(packets::out::GROUP_SETTINGS), g_(g), room_name_(room_name) {}

protected:
    void body(Writer& w) const override {
        w.i32(1).i32(g_.room_id).str(room_name_).boolean(false).boolean(true);
        w.i32(g_.id).str(g_.name).str(g_.description).i32(g_.room_id).i32(g_.colour_one).i32(g_.colour_two).i32(int32_t(g_.state));
        w.i32(g_.rights ? 0 : 1).boolean(false).str("").i32(5);
        const std::vector<BadgePart> parts = badge_parts(g_.badge);
        for (size_t i = 0; i < 5; i++) {
            const BadgePart p = i < parts.size() ? parts[i] : BadgePart{};
            w.i32(p.part).i32(p.colour).i32(p.position);
        }
        w.str(g_.badge).i32(g_.member_count());
    }

private:
    const Group& g_;
    std::string_view room_name_;
};

// A room a group can be bought for, as GroupBuyData lists it.
struct RoomForGroup {
    int32_t id = 0;
    std::string_view name;
};

// GroupBuyData (Arcturus's GuildBuyRoomsComposer): the price, and one's rooms without a group. Arcturus adds 16 ints after them,
// which Nitro does not read.
class GroupBuyDataComposer : public Composer {
public:
    explicit GroupBuyDataComposer(std::vector<RoomForGroup> rooms) : Composer(packets::out::GROUP_BUY_DATA), rooms_(std::move(rooms)) {}

protected:
    void body(Writer& w) const override {
        w.i32(GROUP_PRICE).i32(int32_t(rooms_.size()));
        for (const RoomForGroup& r : rooms_) w.i32(r.id).str(r.name).boolean(false);
    }

private:
    std::vector<RoomForGroup> rooms_;
};

// GroupFurniInfo, for a group's furniture (Arcturus's GuildFurniWidgetComposer): whether the viewer is in the group, or asked to be.
class GroupFurniInfoComposer : public Composer {
public:
    GroupFurniInfoComposer(int32_t item_id, const Group& g, bool joined)
        : Composer(packets::out::GROUP_FURNI_INFO), item_(item_id), g_(g), joined_(joined) {}

protected:
    void body(Writer& w) const override { w.i32(item_).i32(g_.id).str(g_.name).i32(g_.room_id).boolean(joined_).boolean(g_.forum); }

private:
    int32_t item_;
    const Group& g_;
    bool joined_;
};

// The group badges worn in a room (RoomUsersGuildBadges): each group once.
class RoomUsersGuildBadgesComposer : public Composer {
public:
    explicit RoomUsersGuildBadgesComposer(std::vector<const Group*> groups)
        : Composer(packets::out::ROOM_USERS_GUILD_BADGES), groups_(std::move(groups)) {}

protected:
    void body(Writer& w) const override {
        w.i32(int32_t(groups_.size()));
        for (const Group* g : groups_) w.i32(g->id).str(g->badge);
    }

private:
    std::vector<const Group*> groups_;
};

// A unit's favourite group changed, to the room (Arcturus's GuildFavoriteRoomUserUpdateComposer): none is group 0, state 3.
class FavoriteMembershipUpdateComposer : public Composer {
public:
    FavoriteMembershipUpdateComposer(int32_t unit_id, const Group* g)
        : Composer(packets::out::FAVORITE_MEMBERSHIP_UPDATE), unit_(unit_id), g_(g) {}

protected:
    void body(Writer& w) const override {
        w.i32(unit_).i32(g_ ? g_->id : 0).i32(g_ ? int32_t(g_->state) : 3).str(g_ ? std::string_view{g_->name} : "");
    }

private:
    int32_t unit_;
    const Group* g_;
};

// A packet of one or two int32s, as several group answers are.
class GroupIntsComposer : public Composer {
public:
    GroupIntsComposer(uint16_t header, int32_t a) : Composer(header), a_(a), two_(false) {}
    GroupIntsComposer(uint16_t header, int32_t a, int32_t b) : Composer(header), a_(a), b_(b), two_(true) {}

protected:
    void body(Writer& w) const override {
        w.i32(a_);
        if (two_) w.i32(b_);
    }

private:
    int32_t a_, b_ = 0;
    bool two_;
};

}  // namespace hotel
