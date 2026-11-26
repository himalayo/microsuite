// What counts toward which achievement: the hotel's events (hotel/events.hpp) that Arcturus progresses an achievement on, heard here,
// so rooms, furniture and the messenger only say what happened. The achievements these progress are kept in the hotel's
// AchievementStore (hotel/users/achievements.hpp), so progress is made at once, where Arcturus makes it.
//
//   UserLoggedIn        InventoryAchievements, then VipHC up to the club months begun (SubscriptionHabboClub.progressAchievement),
//                       then FriendListSize up to the user's friends (Messenger.checkFriendSizeProgress)
//   ClubJoined          VipHC, as at login
//   FriendshipMade      FriendListSize, for both
//   FurniturePlaced     RoomDecoFurniCount and RoomDecoFurniTypeCount, up to the owner's items and kinds in the room (onPlace)
//   StickyPlaced        NotesLeft, and NotesReceived for the room's owner, in another's room
//   RoomPainted         RoomDecoFloor, RoomDecoWallpaper or RoomDecoLandscape
//   VisitorLeft         RoomDecoHosting 0 for the owner: Arcturus works out the minutes stayed as always 0, which still tells them
//   UserKicked          SelfModKickSeen
//   UserMuted           SelfModMuteSeen
//   RoomModerationSeen  SelfModChatFloodFilterSeen, SelfModChatHearRangeSeen, SelfModChatScrollSpeedSeen, SelfModDoorModeSeen
//   LookSaved           AvatarLooks
//   MottoSaved          Motto
//   RespectGiven        RespectGiven for the giver, then RespectEarned for the one respected
//   UserIgnored         SelfModIgnoreSeen for the one ignoring
#pragma once

namespace hotel {

struct Hotel;

// Adds the listeners, and has the hotel keep the achievements they progress (the Hotel constructor).
void listen_achievement_rules(Hotel& h);

}  // namespace hotel
