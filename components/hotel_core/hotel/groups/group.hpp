// A group (Arcturus's guild): its room, its look, who is in it and who asked to be. Only data; what changes it is
// hotel/groups/membership.hpp. The rooms and users it shows in (a room's group, a user's favourite) see it as a GroupView
// (hotel/rooms/group_view.hpp), its id, name and badge, without depending on this module.
#pragma once

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include "hotel/users/users.hpp"

#include "hotel/rooms/group_view.hpp"

namespace hotel {

// Arcturus's GuildRank: what the guilds_members level_id holds.
enum class GroupRank : int32_t { Owner = 0, Admin = 1, Member = 2, Requested = 3 };
// Arcturus's GuildState. Exclusive groups take requests to join; closed ones take nobody.
enum class GroupState : int32_t { Open = 0, Exclusive = 1, Closed = 2, Large = 3, LargeClosed = 4 };
// Arcturus's SettingsState: who may read, post in or moderate the group's forum.
enum class ForumAccess : int32_t { Everyone = 0, Members = 1, Admins = 2, Owner = 3 };

constexpr size_t GROUP_NAME_MAX_CHARS = 29;          // RequestGuildBuyEvent's and GuildChangeNameDescEvent's limits
constexpr size_t GROUP_DESCRIPTION_MAX_CHARS = 254;
constexpr int32_t GROUP_PRICE = 10;                  // Arcturus's catalog.guild.price, in credits
constexpr size_t MAX_GROUPS_JOINED = 100;            // what joinGuild lets one user be in (or have asked to join)
constexpr size_t MAX_GROUP_MEMBERS = 50000;          // and one group hold
constexpr size_t MAX_GROUP_REQUESTS = 100;           // and ask to join an exclusive one
constexpr int32_t GROUP_MEMBERS_PAGE = 14;           // GuildMembersComposer's page

struct GroupMember {
    int32_t user_id = 0;
    GroupRank rank = GroupRank::Member;
    int64_t since_s = 0;  // when they joined or asked to, in seconds on core::now_us()'s clock (Arcturus's member_since)
};

struct Group final : GroupView {
    int32_t owner_id = 0;
    int32_t room_id = 0;
    std::string description;
    GroupState state = GroupState::Open;
    bool rights = false;  // members may decorate the room
    int32_t colour_one = 1, colour_two = 1;  // a symbol colour and a background colour, by part id
    int64_t created_s = 0;                   // seconds on core::now_us()'s clock
    bool forum = false;
    ForumAccess read_forum = ForumAccess::Everyone, post_messages = ForumAccess::Everyone, post_threads = ForumAccess::Everyone,
                mod_forum = ForumAccess::Admins;
    // Everyone in the group, and who asked to join it, in the order they came; the owner too, from when it was made.
    std::vector<GroupMember> members;

    const GroupMember* member(int32_t user_id) const {
        const auto it = std::ranges::find(members, user_id, &GroupMember::user_id);
        return it == members.end() ? nullptr : &*it;
    }
    GroupMember* member(int32_t user_id) {
        const auto it = std::ranges::find(members, user_id, &GroupMember::user_id);
        return it == members.end() ? nullptr : &*it;
    }
    // In it: an owner, admin or member, not one who only asked (Arcturus's getMembershipStatus MEMBER).
    bool has_member(int32_t user_id) const {
        const GroupMember* m = member(user_id);
        return m && m->rank != GroupRank::Requested;
    }
    bool has_admin(int32_t user_id) const {  // the owner or an admin (Arcturus's getOnlyAdmins)
        const GroupMember* m = member(user_id);
        return m && (m->rank == GroupRank::Owner || m->rank == GroupRank::Admin);
    }
    int32_t member_count() const {
        return int32_t(std::ranges::count_if(members, [](const GroupMember& m) { return m.rank != GroupRank::Requested; }));
    }
    int32_t request_count() const { return int32_t(std::ranges::count(members, GroupRank::Requested, &GroupMember::rank)); }

    bool listed(int32_t user_id) const override { return member(user_id) != nullptr; }
};

// A room's group, or the one a user wears, as the groups know it: every GroupView is a Group.
inline const Group* group_of(const GroupView* g) { return static_cast<const Group*>(g); }

// What groups keep on a user (groups_of(user)): kept by hotel/groups/membership.hpp, not saved with the user (the groups
// save it). The group whose badge they wear is the user's own, User::favourite_group.
struct UserGroups {
    std::vector<int32_t> ids;  // the groups the user is in or asked to join, in the order they did
};

// The user's, made the first time it is asked for (User::module_state, hotel/common/states.hpp).
inline UserGroups& groups_of(User& u) { return u.module_state<UserGroups>(); }
inline const UserGroups& groups_of(const User& u) { return u.module_state<UserGroups>(); }

}  // namespace hotel
