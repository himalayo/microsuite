#include "hotel/games/games.hpp"

#include <cstdint>

#include "hotel/hotel.hpp"
#include "hotel/protocol/codec.hpp"
#include "hotel/protocol/composer.hpp"
#include "hotel/protocol/packets.hpp"
#include "hotel/protocol/router.hpp"
#include "hotel/users/composers.hpp"

namespace hotel {

namespace {

namespace in = packets::in;

constexpr int32_t FREE_GAMES = 10;  // Arcturus's, for every game

// Arcturus's GameCenterAchievementsConfigurationComposer, whose fixed sample (one BaseJump achievement) Nitro's parser reads none of:
// the packet is all Nitro takes from it, so it is sent empty.
class GameAchievementsComposer : public Composer {
public:
    GameAchievementsComposer() : Composer(packets::out::GAME_CENTER_ACHIEVEMENTS) {}
protected:
    void body(Writer&) const override {}
};

// [int32 game][int32 status]: Arcturus's GameCenterGameComposer, always OK (0).
class GameStatusComposer : public Composer {
public:
    explicit GameStatusComposer(int32_t game) : Composer(packets::out::GAME_CENTER_GAME_STATUS), game_(game) {}
protected:
    void body(Writer& w) const override { w.i32(game_).i32(0); }
private:
    int32_t game_;
};

// Arcturus's BaseJumpUnloadGameComposer: game 3, "basejump".
class UnloadGameComposer : public Composer {
public:
    UnloadGameComposer() : Composer(packets::out::GAME_CENTER_UNLOAD_GAME) {}
protected:
    void body(Writer& w) const override { w.i32(3).str("basejump"); }
};

bool on_game_list(Hotel&, Connection& c, Reader&) { return send(c, GameAchievementsComposer{}), true; }

bool on_account_status(Hotel&, Connection& c, Reader& r) {
    const int32_t game = r.i32();
    if (!r.ok()) return false;
    return send(c, GameCenterAccountInfoComposer{game, FREE_GAMES}), true;
}

bool on_game_status(Hotel&, Connection& c, Reader& r) {
    const int32_t game = r.i32();
    if (!r.ok()) return false;
    return send(c, GameStatusComposer{game}), true;
}

bool on_leave_game(Hotel&, Connection& c, Reader&) { return send(c, UnloadGameComposer{}), true; }

}  // namespace

void route_games(Router& router) {
    router.add(in::GAME_CENTER_GET_GAMES, on_game_list);
    router.add(in::GAME_CENTER_GET_ACCOUNT_STATUS, on_account_status);
    router.add(in::GAME_CENTER_GET_GAME_STATUS, on_game_status);
    router.add(in::GAME_CENTER_LEAVE_GAME, on_leave_game);
}

}  // namespace hotel
