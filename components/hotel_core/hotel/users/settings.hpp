// The user's client settings (User::ClientSettings): volumes, old chat, blocking room invites and camera follow, the UI flags and
// the chat bubble, as Arcturus's RequestMeMenuSettingsEvent and its Save*Event handlers. Each is kept with the user and saved; the
// client is told them in MeMenuSettings, on InfoRetrieve or when it asks.
#pragma once

#include <cstdint>

namespace hotel {

struct Hotel;

struct Connection;
class Reader;

// MeMenuSettings, the user's settings.
bool on_get_settings(Hotel& h, Connection& c, Reader& r);
// [int32 system][int32 furni][int32 trax], each kept within 0 to 100.
bool on_save_volumes(Hotel& h, Connection& c, Reader& r);
// [bool]: old chat, blocking room invites or blocking camera follow, by the packet's header.
bool on_save_setting(Connection& c, uint16_t header, Reader& r);
// [int32 flags]
bool on_save_ui_flags(Hotel& h, Connection& c, Reader& r);
// [int32 bubble]: an unknown one is the normal bubble; the staff ones (23, 33, 34) need acc_anychatcolor, else nothing changes.
bool on_save_chat_bubble(Hotel& h, Connection& c, Reader& r);

// [int32 room]: the user's home room, any id they give (as Arcturus's SetHomeRoomEvent); NavigatorHomeRoom when it changes.
bool on_set_home_room(Hotel& h, Connection& c, Reader& r);

}  // namespace hotel
