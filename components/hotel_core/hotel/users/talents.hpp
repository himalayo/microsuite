// Talent tracks (Arcturus's TalentTrackLevel and AchievementManager's talent handling): levels a user reaches by doing achievements,
// each giving perks, badges and furniture. The tracks come from Redis's talents:<type> (scripts/load_achievements.py), read once and
// kept, as they are a few short lines. A user's level on each is User::talent_levels.
//
// A user is at the last level of a track whose achievements all have progress of at least the level the track names for them (the
// level's number compared with the progress, as Arcturus compares them), counting from the first and stopping at the first level not
// done. Whenever the user progresses an achievement of a track (AchievementProgressed), that level is worked out: one higher than
// theirs gives them each level from theirs to it, again theirs too, as Arcturus loops (TalentLevelUp, its badges, the TRADE perk).
// Both only while hotel.talenttrack.enabled.
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "hotel/events.hpp"

namespace hotel {

struct Hotel;
struct Connection;
class Reader;

enum class TalentTrack : uint8_t { Citizenship = 0, Helper = 1 };

// The track named so, any case (Java's TalentTrackType.valueOf(name.toUpperCase())).
std::optional<TalentTrack> talent_track_named(std::string_view name);
std::string_view talent_track_name(TalentTrack t);  // "citizenship" or "helper"

struct TalentTask {
    int32_t achievement_id = 0;
    std::string name;   // the achievement's
    int32_t level = 0;  // what the track asks of it
};

struct TalentReward {
    int32_t definition_id = 0;
    std::string name;
    int32_t sprite_id = 0;
};

struct TalentLevel {
    int32_t level = 0;
    std::vector<TalentTask> tasks;       // in the order the track lists them
    std::vector<TalentReward> furniture;  // given on reaching it
    std::vector<std::string> perks, badges;

    // A talents:<type> line; nullopt when it is not one.
    static std::optional<TalentLevel> parse(std::string_view line);
};

class TalentStore {
public:
    using Levels = std::vector<TalentLevel>;
    // The track's levels, in ascending order, once read; done(nullptr) when Redis cannot be reached. Runs on the game thread, at
    // once when they have been read before. Asked for while a reading of the track is under way, it waits for that reading: logins
    // at once after a start read each track once, not once each.
    void fetch(TalentTrack t, std::function<void(const Levels*)> done);

private:
    std::optional<Levels> tracks_[2];
    std::vector<std::function<void(const Levels*)>> waiting_[2];  // for the reading under way
};

// The level the user is at on the track, as the header says; -1 when not even the first is done.
int32_t talent_level_reached(const User& u, const TalentStore::Levels& levels);

// [str track]: TalentTrack, the track's levels with each achievement's progress, while hotel.talenttrack.enabled. An unknown track
// gets nothing.
bool on_talent_track(Hotel& h, Connection& c, Reader& r);

// [str track]: TalentTrackLevel, which Arcturus answers for any track with level 4 of 4 (UserCitizinShipComposer).
bool on_talent_track_level(Hotel& h, Connection& c, Reader& r);

// On AchievementProgressed, as the header says.
void listen_talents(Events& events);

}  // namespace hotel
