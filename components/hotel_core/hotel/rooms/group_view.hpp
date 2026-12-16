// A group as the rooms and users that show it see it: a room's group (Room::group), the one a user wears (User::favourite_group).
// What a group is beyond this, and what groups do, is hotel/groups/'s, whose Group is one of these: the rooms and users read a group
// without depending on the groups module.
#pragma once

#include <cstdint>
#include <string>

namespace hotel {

struct GroupView {
    int32_t id = 0;
    std::string name;
    // Arcturus's badge code: "b" and the base, then "s" and each symbol, each as 3 digits of part, 2 of colour and 1 of position.
    std::string badge;

    // In it, or asked to be (Arcturus's getGuildMember): what a room's info shows as the viewer being a member.
    virtual bool listed(int32_t user_id) const = 0;

protected:
    GroupView() = default;
    GroupView(const GroupView&) = default;
    GroupView& operator=(const GroupView&) = default;
    ~GroupView() = default;
};

}  // namespace hotel
