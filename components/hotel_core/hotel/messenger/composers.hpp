// Outgoing packets of the messenger: the friend list, requests, search and chat.
#pragma once

#include <cstdint>
#include <limits>
#include <ranges>
#include <span>
#include <string_view>

#include "hotel/messenger/friend_graph.hpp"
#include "hotel/protocol/composer.hpp"
#include "hotel/protocol/packets.hpp"
#include "hotel/users/users.hpp"

namespace hotel {

// The answer to RequestInitFriends, before the Friends pages: the friend limits, and the categories (none: Arcturus never creates
// any). acc_infinite_friends lifts the limits.
class MessengerInitComposer : public Composer {
public:
    explicit MessengerInitComposer(const User& usr) : Composer(packets::out::MESSENGER_INIT), infinite_(allowed(usr.rank().infinite_friends, false)) {}
protected:
    void body(Writer& w) const override {
        constexpr int32_t INFINITE = std::numeric_limits<int32_t>::max();
        w.i32(infinite_ ? INFINITE : MAXIMUM_FRIENDS).i32(1337).i32(infinite_ ? INFINITE : MAXIMUM_FRIENDS_HC).i32(0);
    }
private:
    bool infinite_;
};

namespace detail {
// One friend, as Friends and UpdateFriend write them (Arcturus's MessengerBuddy.serialize). relation is the one the receiver picked.
inline void write_friend(Writer& w, const User& u, Relation relation, bool with_look) {
    w.i32(u.id).str(u.username()).i32(u.gender() == "M" ? 0 : 1).boolean(u.online()).boolean(u.in_room());
    w.str(with_look ? std::string_view{u.look()} : "").i32(0).str(u.motto());  // category: none, Arcturus never creates any
    w.str("").str("");  // last seen, real name
    w.boolean(false).boolean(false).boolean(false);  // offline messaging, and two unknowns
    w.i16(int16_t(relation));
}
}  // namespace detail

// One page of a user's friends, read from the graph while it is written. A friend's look is only sent while they are online.
class FriendsComposer : public Composer {
public:
    FriendsComposer(const FriendGraph& graph, const User& usr, int32_t total_pages, int32_t page)
        : Composer(packets::out::FRIENDS), graph_(graph), user_id_(usr.id), total_pages_(total_pages), page_(page) {}
protected:
    void body(Writer& w) const override {
        auto friends = graph_.friends_of(user_id_) | std::views::drop(size_t(page_) * FRIENDS_PER_PAGE) |
                       std::views::take(FRIENDS_PER_PAGE);
        w.i32(total_pages_).i32(page_).i32(int32_t(std::ranges::distance(friends)));
        for (const FriendRef f : friends) detail::write_friend(w, f.user(), f.relation(), f.user().online());
    }
private:
    const FriendGraph& graph_;
    int32_t user_id_;
    int32_t total_pages_;
    int32_t page_;
};

// The answer to GetFriendRequests: the requests the user got, oldest first, as each sender's id, name and look (Arcturus's
// LoadFriendRequestsComposer). Nitro takes the id as both the request's and the sender's.
class LoadFriendRequestsComposer : public Composer {
public:
    LoadFriendRequestsComposer(const FriendGraph& graph, const User& usr)
        : Composer(packets::out::LOAD_FRIEND_REQUESTS), graph_(graph), user_id_(usr.id) {}
protected:
    void body(Writer& w) const override {
        auto senders = graph_.requests_to(user_id_);  // not const: a filter_view can only be iterated when mutable
        const auto count = int32_t(std::ranges::distance(senders));
        w.i32(count).i32(count);  // the total, then the number in this packet: always all of them
        for (const int32_t id : senders) {
            const User& u = *graph_.users().find_by_id(id);  // senders are users: remove_user drops their requests
            w.i32(id).str(u.username()).str(u.look());
        }
    }
private:
    const FriendGraph& graph_;
    int32_t user_id_;
};

// A change to one friend in the receiver's list: added, updated, or removed (then only the id is sent), as Arcturus's
// UpdateFriendComposer. No categories.
class UpdateFriendComposer : public Composer {
public:
    enum class Action : int32_t { Removed = -1, Updated = 0, Added = 1 };
    // relation: the one the receiver picked for the friend.
    UpdateFriendComposer(const User& friend_user, Relation relation, Action action)
        : Composer(packets::out::UPDATE_FRIEND), friend_(friend_user), relation_(relation), action_(action) {}
protected:
    void body(Writer& w) const override {
        w.i32(0).i32(1).i32(int32_t(action_));  // categories, updates, and this one's action
        if (action_ == Action::Removed)
            w.i32(friend_.id);
        else
            detail::write_friend(w, friend_, relation_, true);
    }
private:
    const User& friend_;
    Relation relation_;
    Action action_;
};

// Friends removed from the receiver's list: UpdateFriend with only removals (Arcturus's RemoveFriendComposer).
class RemoveFriendsComposer : public Composer {
public:
    explicit RemoveFriendsComposer(std::span<const int32_t> ids) : Composer(packets::out::UPDATE_FRIEND), ids_(ids) {}
protected:
    void body(Writer& w) const override {
        w.i32(0).i32(int32_t(ids_.size()));  // no categories, then one removal per id
        for (const int32_t id : ids_) w.i32(int32_t(UpdateFriendComposer::Action::Removed)).i32(id);
    }
private:
    std::span<const int32_t> ids_;
};

// A friend request has arrived, from this user (Arcturus's FriendRequestComposer).
class NewFriendRequestComposer : public Composer {
public:
    explicit NewFriendRequestComposer(const User& from) : Composer(packets::out::NEW_FRIEND_REQUEST), from_(from) {}
protected:
    void body(Writer& w) const override { w.i32(from_.id).str(from_.username()).str(from_.look()); }
private:
    const User& from_;
};

// The answer to SearchUser: the matching friends, then the other matching users (Arcturus's UserSearchResultComposer, with its
// gender always 1 and its empty last-online and real-name fields). An other's look is only sent while they are online.
class UserSearchResultComposer : public Composer {
public:
    UserSearchResultComposer(std::span<const User* const> friends, std::span<const User* const> others)
        : Composer(packets::out::USER_SEARCH_RESULT), friends_(friends), others_(others) {}
protected:
    void body(Writer& w) const override {
        for (const bool are_friends : {true, false}) {
            const auto users = are_friends ? friends_ : others_;
            w.i32(int32_t(users.size()));
            for (const User* u : users) {
                w.i32(u->id).str(u->username()).str(u->motto()).boolean(false).boolean(false).str("").i32(1);
                w.str(are_friends || u->online() ? std::string_view{u->look()} : "").str("");
            }
        }
    }
private:
    std::span<const User* const> friends_;
    std::span<const User* const> others_;
};

// A private message from a friend (Arcturus's FriendChatMessageComposer), delivered at once: 0 seconds since it was sent.
class FriendChatMessageComposer : public Composer {
public:
    FriendChatMessageComposer(int32_t from_id, std::string_view message)
        : Composer(packets::out::FRIEND_CHAT_MESSAGE), from_id_(from_id), message_(message) {}
protected:
    void body(Writer& w) const override { w.i32(from_id_).str(message_).i32(0); }
private:
    int32_t from_id_;
    std::string_view message_;
};

// Why a friend request could not be made or accepted (Arcturus's FriendRequestErrorComposer).
class FriendRequestErrorComposer : public Composer {
public:
    enum class Error : int32_t { OwnListFull = 1, TargetListFull = 2, TargetNotAccepting = 3, TargetNotFound = 4 };
    explicit FriendRequestErrorComposer(Error e) : Composer(packets::out::FRIEND_REQUEST_ERROR), error_(e) {}
protected:
    void body(Writer& w) const override { w.i32(0).i32(int32_t(error_)); }  // the client message id, unused, then the error
private:
    Error error_;
};

// An invitation to the sender's room (Arcturus's RoomInviteComposer).
class RoomInviteComposer : public Composer {
public:
    RoomInviteComposer(int32_t from_id, std::string_view message)
        : Composer(packets::out::ROOM_INVITE), from_id_(from_id), message_(message) {}
protected:
    void body(Writer& w) const override { w.i32(from_id_).str(message_); }
private:
    int32_t from_id_;
    std::string_view message_;
};

// Why a friend could not be followed (Arcturus's StalkErrorComposer).
class FollowFriendFailedComposer : public Composer {
public:
    enum class Error : int32_t { NotInFriendList = 0, FriendOffline = 1, FriendNotInRoom = 2, FriendBlockedFollowing = 3 };
    explicit FollowFriendFailedComposer(Error e) : Composer(packets::out::FOLLOW_FRIEND_FAILED), error_(e) {}
protected:
    void body(Writer& w) const override { w.i32(int32_t(error_)); }
private:
    Error error_;
};

// Whether a room to make friends in was found (Arcturus's FriendFindingRoomComposer, which writes it as an int Nitro reads the
// first byte of).
class FindFriendsProcessResultComposer : public Composer {
public:
    explicit FindFriendsProcessResultComposer(bool found) : Composer(packets::out::FIND_FRIENDS_PROCESS_RESULT), found_(found) {}
protected:
    void body(Writer& w) const override { w.boolean(found_); }
private:
    bool found_;
};

}  // namespace hotel
