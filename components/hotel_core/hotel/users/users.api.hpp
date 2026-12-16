// Written by scripts/gen_protos.sh (scripts/gen_api.py) from hotel/users/users.proto: change the .proto, not this.

// The users module's API (hotel/users): who the users are, what their rank lets them do, and telling them things. A user is found
// by id, or by name in any case (as Arcturus's HabboManager.getHabbo and Room.getHabbo look one up).
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "hotel/api/api.hpp"
#include "hotel/api/typed.hpp"
#include "hotel/users/users.pb.h"

namespace hotel::api::users {

struct Done {};

struct Nothing {};

// By id, or by name (any case). online: only a user who is online; room_id: only one in that room.
struct GetUser {
    // by: one of these
    std::optional<int32_t> user_id = std::nullopt;
    std::optional<std::string> username = std::nullopt;
    bool online = false;
    int32_t room_id = 0;
};

struct User {
    int32_t id = 0;
    std::string username = {};
    int32_t rank = 0;
    bool online = false;
    int32_t room_id = 0;  // the room they are in, 0 for none
    bool club = false;  // a club member now
    bool can_trade = false;
    bool ignore_bots = false;
    bool ignore_pets = false;
    int32_t chat_color = 0;  // their chat bubble
    std::string rank_name = {};
    std::string look = {};
    std::string gender = {};  // "M" or "F"
    std::string motto = {};
};

struct Users {
    std::vector<User> users = {};
};

// Whether the user's rank has an Arcturus permission (an acc_ column of the permissions table: acc_enable_others...). One the
// hotel does not know is refused to everyone, as Arcturus refuses a column its table lacks.
struct HasPermission {
    int32_t user_id = 0;
    std::string permission = {};
};

struct Allowed {
    bool allowed = false;
};

// What is set changes, and is saved; the rest stays.
struct SetUser {
    int32_t user_id = 0;
    std::optional<bool> ignore_bots = std::nullopt;  // bots' chat not heard (Arcturus's ignoreBots)
    std::optional<bool> ignore_pets = std::nullopt;
    std::optional<bool> can_trade = std::nullopt;  // may trade (Arcturus's allowTrade); the user is not told: SendPerks
};

struct CountOnline {};

struct Count {
    int32_t count = 0;
};

// A message box (Arcturus's Habbo.alert).
struct Alert {
    int32_t user_id = 0;
    std::string text = {};
};

// The client's "messages for you" window (MessagesForYouComposer).
struct ShowMessages {
    int32_t user_id = 0;
    std::vector<std::string> messages = {};
};

// Their perks sent again (UserPerks): what they may do now.
struct SendPerks {
    int32_t user_id = 0;
};

// An alert to every online user, hAPI's hotel-wide alert: a staff alert (Arcturus's StaffAlertWithLinkComposer), with a link or ""
// for none; or plain, a message box (its GenericAlertComposer), as Arcturus's RCON hotelalert sends one without a link.
struct AlertAll {
    std::string text = {};
    std::string link = {};
    bool plain = false;
};

// Their connection closed, as Arcturus's channel.close(): logged out, out of their room.
struct Disconnect {
    int32_t user_id = 0;
};

// The online users from a rank up, by id.
struct ListOnline {
    int32_t min_rank = 0;
};

// Their look and gender changed, and saved; the room they are in shown it (RoomUserData). told: what the user is sent.
struct SetLook {
    enum class Told : int32_t {
        FIGURE = hotel_users_SetLook_Told_FIGURE,
        USER_DATA = hotel_users_SetLook_Told_USER_DATA,
    };
    int32_t user_id = 0;
    std::string look = {};
    std::string gender = {};  // "M" or "F"; "" keeps theirs
    Told told = Told{};
};

// What staff are told of a user (Arcturus's :userinfo): their account, standing and activity.
struct Describe {
    // by: one of these
    std::optional<int32_t> user_id = std::nullopt;
    std::optional<std::string> username = std::nullopt;
};

struct Currency {
    int32_t type = 0;
    int32_t amount = 0;
};

struct Details {
    User user = {};
    int32_t achievement_score = 0;
    int32_t total_bans = 0;
    bool banned = false;
    std::string ban_reason = {};
    int64_t banned_until_s = 0;  // seconds since the epoch
    int32_t credits = 0;
    std::vector<Currency> currencies = {};
    std::string room_name = {};  // the room they are in, "" for none
    int32_t respect_left = 0;
    int32_t pet_respect_left = 0;
    int64_t created_s = 0;  // seconds since the epoch
    int64_t last_online_s = 0;
};

// Each struct to its nanopb form (pointing at it, and at what arena holds: both outlive the encoding), and back.
void to_pb(const Done& m, hotel_users_Done& p, Arena& arena);
Done from_pb(const hotel_users_Done& p);
void to_pb(const Nothing& m, hotel_users_Nothing& p, Arena& arena);
Nothing from_pb(const hotel_users_Nothing& p);
void to_pb(const GetUser& m, hotel_users_GetUser& p, Arena& arena);
GetUser from_pb(const hotel_users_GetUser& p);
void to_pb(const User& m, hotel_users_User& p, Arena& arena);
User from_pb(const hotel_users_User& p);
void to_pb(const Users& m, hotel_users_Users& p, Arena& arena);
Users from_pb(const hotel_users_Users& p);
void to_pb(const HasPermission& m, hotel_users_HasPermission& p, Arena& arena);
HasPermission from_pb(const hotel_users_HasPermission& p);
void to_pb(const Allowed& m, hotel_users_Allowed& p, Arena& arena);
Allowed from_pb(const hotel_users_Allowed& p);
void to_pb(const SetUser& m, hotel_users_SetUser& p, Arena& arena);
SetUser from_pb(const hotel_users_SetUser& p);
void to_pb(const CountOnline& m, hotel_users_CountOnline& p, Arena& arena);
CountOnline from_pb(const hotel_users_CountOnline& p);
void to_pb(const Count& m, hotel_users_Count& p, Arena& arena);
Count from_pb(const hotel_users_Count& p);
void to_pb(const Alert& m, hotel_users_Alert& p, Arena& arena);
Alert from_pb(const hotel_users_Alert& p);
void to_pb(const ShowMessages& m, hotel_users_ShowMessages& p, Arena& arena);
ShowMessages from_pb(const hotel_users_ShowMessages& p);
void to_pb(const SendPerks& m, hotel_users_SendPerks& p, Arena& arena);
SendPerks from_pb(const hotel_users_SendPerks& p);
void to_pb(const AlertAll& m, hotel_users_AlertAll& p, Arena& arena);
AlertAll from_pb(const hotel_users_AlertAll& p);
void to_pb(const Disconnect& m, hotel_users_Disconnect& p, Arena& arena);
Disconnect from_pb(const hotel_users_Disconnect& p);
void to_pb(const ListOnline& m, hotel_users_ListOnline& p, Arena& arena);
ListOnline from_pb(const hotel_users_ListOnline& p);
void to_pb(const SetLook& m, hotel_users_SetLook& p, Arena& arena);
SetLook from_pb(const hotel_users_SetLook& p);
void to_pb(const Describe& m, hotel_users_Describe& p, Arena& arena);
Describe from_pb(const hotel_users_Describe& p);
void to_pb(const Currency& m, hotel_users_Currency& p, Arena& arena);
Currency from_pb(const hotel_users_Currency& p);
void to_pb(const Details& m, hotel_users_Details& p, Arena& arena);
Details from_pb(const hotel_users_Details& p);

// The users module's calls, each with what it answers (Done: its status alone). Every call of Request, under its name: the typed
// API (hotel/users/users.api.hpp, hotel/api/client.hpp) is written from it by scripts/gen_protos.sh.
class Api {
public:
    static constexpr uint32_t MODULE = hotel_api_Request_users_tag;  // Grants::module<Api>()

    explicit Api(Local& local) : local_(local) {}

    // Each call: false when the hotel would not take it (its queue is full, or the client is disconnected), and then is
    // not called. then gets the answer on the client's thread; none, and the answer is not waited for.

    // By id, or by name (any case). online: only a user who is online; room_id: only one in that room.
    bool get_user(const GetUser& request, Then<User> then = {}) const;
    // Whether the user's rank has an Arcturus permission (an acc_ column of the permissions table: acc_enable_others...). One the
    // hotel does not know is refused to everyone, as Arcturus refuses a column its table lacks.
    bool has_permission(const HasPermission& request, Then<Allowed> then = {}) const;
    // What is set changes, and is saved; the rest stays.
    bool set_user(const SetUser& request, Then<Done> then = {}) const;
    bool count_online(const CountOnline& request, Then<Count> then = {}) const;
    // A message box (Arcturus's Habbo.alert).
    bool alert(const Alert& request, Then<Done> then = {}) const;
    // The client's "messages for you" window (MessagesForYouComposer).
    bool show_messages(const ShowMessages& request, Then<Done> then = {}) const;
    // Their perks sent again (UserPerks): what they may do now.
    bool send_perks(const SendPerks& request, Then<Done> then = {}) const;
    // An alert to every online user, hAPI's hotel-wide alert: a staff alert (Arcturus's StaffAlertWithLinkComposer), with a link or ""
    // for none; or plain, a message box (its GenericAlertComposer), as Arcturus's RCON hotelalert sends one without a link.
    bool alert_all(const AlertAll& request, Then<Done> then = {}) const;
    // Their connection closed, as Arcturus's channel.close(): logged out, out of their room.
    bool disconnect(const Disconnect& request, Then<Done> then = {}) const;
    // The online users from a rank up, by id.
    bool list_online(const ListOnline& request, Then<Users> then = {}) const;
    // Their look and gender changed, and saved; the room they are in shown it (RoomUserData). told: what the user is sent.
    bool set_look(const SetLook& request, Then<Done> then = {}) const;
    // What staff are told of a user (Arcturus's :userinfo): their account, standing and activity.
    bool describe(const Describe& request, Then<Details> then = {}) const;

    // From now on, this module's events (those sent to every client that subscribed; some come unasked).
    bool subscribe() const { return local_.subscribe({hotel_api_Event_users_tag}); }

    // An event of this module, to its handler (Client calls it).
    void dispatch(const hotel_users_Event& event) const;

private:
    Local& local_;
};

}  // namespace hotel::api::users

namespace hotel::api {

template <>
struct CallOf<users::GetUser> {
    static constexpr uint32_t module = hotel_api_Request_users_tag;
    static constexpr uint32_t call = hotel_users_Request_get_user_tag;
};
template <>
struct CallOf<users::HasPermission> {
    static constexpr uint32_t module = hotel_api_Request_users_tag;
    static constexpr uint32_t call = hotel_users_Request_has_permission_tag;
};
template <>
struct CallOf<users::SetUser> {
    static constexpr uint32_t module = hotel_api_Request_users_tag;
    static constexpr uint32_t call = hotel_users_Request_set_user_tag;
};
template <>
struct CallOf<users::CountOnline> {
    static constexpr uint32_t module = hotel_api_Request_users_tag;
    static constexpr uint32_t call = hotel_users_Request_count_online_tag;
};
template <>
struct CallOf<users::Alert> {
    static constexpr uint32_t module = hotel_api_Request_users_tag;
    static constexpr uint32_t call = hotel_users_Request_alert_tag;
};
template <>
struct CallOf<users::ShowMessages> {
    static constexpr uint32_t module = hotel_api_Request_users_tag;
    static constexpr uint32_t call = hotel_users_Request_show_messages_tag;
};
template <>
struct CallOf<users::SendPerks> {
    static constexpr uint32_t module = hotel_api_Request_users_tag;
    static constexpr uint32_t call = hotel_users_Request_send_perks_tag;
};
template <>
struct CallOf<users::AlertAll> {
    static constexpr uint32_t module = hotel_api_Request_users_tag;
    static constexpr uint32_t call = hotel_users_Request_alert_all_tag;
};
template <>
struct CallOf<users::Disconnect> {
    static constexpr uint32_t module = hotel_api_Request_users_tag;
    static constexpr uint32_t call = hotel_users_Request_disconnect_tag;
};
template <>
struct CallOf<users::ListOnline> {
    static constexpr uint32_t module = hotel_api_Request_users_tag;
    static constexpr uint32_t call = hotel_users_Request_list_online_tag;
};
template <>
struct CallOf<users::SetLook> {
    static constexpr uint32_t module = hotel_api_Request_users_tag;
    static constexpr uint32_t call = hotel_users_Request_set_look_tag;
};
template <>
struct CallOf<users::Describe> {
    static constexpr uint32_t module = hotel_api_Request_users_tag;
    static constexpr uint32_t call = hotel_users_Request_describe_tag;
};

}  // namespace hotel::api

namespace hotel {
struct Hotel;
}

namespace hotel::users_api {

// What the hotel serves (hotel/users/api.cpp defines each), on the game thread: the request, and where its
// answer goes (once, now or later).
void get_user(Hotel& h, const ::hotel::api::users::GetUser& request, api::Answer<::hotel::api::users::User> answer);
void has_permission(Hotel& h, const ::hotel::api::users::HasPermission& request, api::Answer<::hotel::api::users::Allowed> answer);
void set_user(Hotel& h, const ::hotel::api::users::SetUser& request, api::Answer<::hotel::api::users::Done> answer);
void count_online(Hotel& h, const ::hotel::api::users::CountOnline& request, api::Answer<::hotel::api::users::Count> answer);
void alert(Hotel& h, const ::hotel::api::users::Alert& request, api::Answer<::hotel::api::users::Done> answer);
void show_messages(Hotel& h, const ::hotel::api::users::ShowMessages& request, api::Answer<::hotel::api::users::Done> answer);
void send_perks(Hotel& h, const ::hotel::api::users::SendPerks& request, api::Answer<::hotel::api::users::Done> answer);
void alert_all(Hotel& h, const ::hotel::api::users::AlertAll& request, api::Answer<::hotel::api::users::Done> answer);
void disconnect(Hotel& h, const ::hotel::api::users::Disconnect& request, api::Answer<::hotel::api::users::Done> answer);
void list_online(Hotel& h, const ::hotel::api::users::ListOnline& request, api::Answer<::hotel::api::users::Users> answer);
void set_look(Hotel& h, const ::hotel::api::users::SetLook& request, api::Answer<::hotel::api::users::Done> answer);
void describe(Hotel& h, const ::hotel::api::users::Describe& request, api::Answer<::hotel::api::users::Details> answer);

// A request to the module, to its handler (hotel/api/api.cpp calls it): BAD_REQUEST for a call it does not know.
void serve(Hotel& h, const api::Reply& reply, const hotel_users_Request& request);

}  // namespace hotel::users_api
