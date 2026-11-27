// The game center, as far as Arcturus has one (its gamecenter events): no game is played, and the client's questions are answered as
// Arcturus answers them. The game list and each game's account (GameCenterGameListComposer, GameCenterAccountInfoComposer) are sent at
// login too (hotel/users/composers.hpp).
//
//   the game list (741)          GameCenterAchievementsConfigurationComposer, empty: Nitro reads nothing of Arcturus's sample
//   a game's account (3171)      GameCenterAccountInfoComposer: 10 free games left
//   a game's status (11)         GameCenterGameComposer: OK
//   leaving a game (3207)        BaseJumpUnloadGameComposer: BaseJump unloaded, whichever game it was
// Joining (1458) loads Arcturus's BaseJump from a web host for games 3 and 4, which this hotel has none of; it is not answered, as
// Arcturus answers no other game. Weekly rewards are not answered, as Arcturus's are not.
#pragma once

namespace hotel {

class Router;

void route_games(Router& router);

}  // namespace hotel
