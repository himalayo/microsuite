#include "hotel/users/talents.hpp"

#include <algorithm>
#include <charconv>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "core/redis.hpp"
#include "hotel/common/fields.hpp"
#include "hotel/common/settings.hpp"
#include "hotel/common/text.hpp"
#include "hotel/hotel.hpp"
#include "hotel/inventory/composers.hpp"
#include "hotel/protocol/codec.hpp"
#include "hotel/protocol/composer.hpp"
#include "hotel/protocol/packets.hpp"
#include "hotel/users/achievements.hpp"
#include "hotel/users/composers.hpp"
#include "hotel/users/furniture.hpp"
#include "hotel/users/users.hpp"
#include "platform/platform.hpp"

namespace hotel {

namespace {

const char* TAG = "talents";
constexpr const char* ENABLED = "hotel.talenttrack.enabled";

enum class LevelState : int32_t { Locked = 0, InProgress = 1, Completed = 2 };  // Arcturus's TalentTrackState

bool number(std::string_view s, int32_t& out) {
    const auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), out);
    return ec == std::errc{} && end == s.data() + s.size();
}

std::string talents_key(TalentTrack t) { return "talents:" + std::string(talent_track_name(t)); }

// Java's name(): the type in capitals, as TalentLevelUpdateComposer sends it.
std::string upper_name(TalentTrack t) {
    std::string s(talent_track_name(t));
    for (char& ch : s) ch = char(ch - 'a' + 'A');
    return s;
}

// A task as the track shows it: its achievement's levels, for the user's progress.
struct ShownTask {
    const TalentTask* task;
    std::optional<Achievement> achievement;  // its levels; none when Redis has no such achievement
};

// Arcturus's TalentTrackComposer: each level with its state from the user's level, and each task's: in progress or done (whether
// the progress reaches the level the achievement is at, or its first), counted against that level's progress.
class TalentTrackComposer : public Composer {
public:
    TalentTrackComposer(TalentTrack t, const User& u, const TalentStore::Levels& levels, std::span<const ShownTask> tasks)
        : Composer(packets::out::TALENT_TRACK), track_(t), user_(u), levels_(levels), tasks_(tasks) {}

protected:
    void body(Writer& w) const override {
        w.str(talent_track_name(track_)).i32(int32_t(levels_.size()));
        const int32_t mine = user_.talent_levels[size_t(track_)];
        size_t next_task = 0;
        for (const TalentLevel& level : levels_) {
            const LevelState state = mine + 1 == level.level ? LevelState::InProgress
                                     : mine >= level.level   ? LevelState::Completed
                                                             : LevelState::Locked;
            w.i32(level.level).i32(int32_t(state)).i32(int32_t(level.tasks.size()));
            for (const TalentTask& task : level.tasks) {
                const ShownTask& shown = tasks_[next_task++];
                const int32_t progress = std::max<int32_t>(0, user_.achievement_progress(task.achievement_id));
                std::optional<AchievementLevel> at;
                if (shown.achievement) {
                    at = achievement_state(*shown.achievement, progress).current;
                    if (!at) for_each_level(shown.achievement->levels, [&at](const AchievementLevel& l) {
                            if (l.level == 1) at = l;  // Arcturus's firstLevel
                        });
                }
                const int32_t task_state = state == LevelState::Locked ? 0 : at && at->progress <= progress ? 2 : 1;
                w.i32(task.achievement_id).i32(task.level).str("ACH_" + task.name + std::to_string(task.level));
                w.i32(task_state).i32(progress).i32(at ? at->progress : 0);
            }
            if (level.perks.empty()) {
                w.i32(-1);
            } else {
                w.i32(int32_t(level.perks.size()));
                for (const std::string& p : level.perks) w.str(p);
            }
            if (level.furniture.empty()) {
                w.i32(-1);
            } else {
                w.i32(int32_t(level.furniture.size()));
                for (const TalentReward& f : level.furniture) w.str(f.name).i32(0);
            }
        }
    }

private:
    TalentTrack track_;
    const User& user_;
    const TalentStore::Levels& levels_;
    std::span<const ShownTask> tasks_;
};

// A level reached (Arcturus's TalentLevelUpdateComposer).
class TalentLevelUpComposer : public Composer {
public:
    TalentLevelUpComposer(TalentTrack t, const TalentLevel& level) : Composer(packets::out::TALENT_TRACK_LEVEL_UP), track_(t), level_(level) {}

protected:
    void body(Writer& w) const override {
        w.str(upper_name(track_)).i32(level_.level).i32(int32_t(level_.perks.size()));
        for (const std::string& p : level_.perks) w.str(p);
        w.i32(int32_t(level_.furniture.size()));
        for (const TalentReward& f : level_.furniture) w.str(f.name).i32(f.sprite_id);
    }

private:
    TalentTrack track_;
    const TalentLevel& level_;
};

class TalentTrackLevelComposer : public Composer {
public:
    explicit TalentTrackLevelComposer(std::string_view track) : Composer(packets::out::TALENT_TRACK_LEVEL), track_(track) {}

protected:
    void body(Writer& w) const override { w.str(track_).i32(4).i32(4); }

private:
    std::string_view track_;
};

// What reaching the level gives (handleTalentTrackAchievement): its furniture, its badges the user lacks, the TRADE perk; then the
// client is told.
void reach(User& u, TalentTrack t, const TalentLevel& level) {
    std::vector<int32_t> given;
    for (const TalentReward& f : level.furniture)
        if (const inventory::Item* item = u.inventory.items.add(f.definition_id)) given.push_back(item->id);
    if (!given.empty()) notify_new_items(u, given);
    for (const std::string& badge : level.badges)
        if (!badge.empty() && !u.inventory.badges.find(badge)) {
            u.inventory.badges.add(badge);
            send_to(u, AddUserBadgeComposer{0, badge});
        }
    for (const std::string& perk : level.perks)
        if (text::iequals(perk, "TRADE")) u.perk_trade = true;
    u.mark_saved();
    send_to(u, TalentLevelUpComposer{t, level});
}

void on_progressed(Hotel& h, const AchievementProgressed& e) {
    for (const TalentTrack t : {TalentTrack::Citizenship, TalentTrack::Helper}) {
        h.talents.fetch(t, [&h, t, user_id = e.user.id, achievement = e.achievement_id](const TalentStore::Levels* levels) {
            if (!levels) return;
            const bool in_track = std::ranges::any_of(*levels, [achievement](const TalentLevel& l) {
                return std::ranges::any_of(l.tasks, [achievement](const TalentTask& task) { return task.achievement_id == achievement; });
            });
            User* u = h.users.find_by_id(user_id);
            if (!in_track || !u) return;
            with_settings(h, *u, {ENABLED}, [t, levels](Hotel&, User& u, const Settings& s) {
                if (!s.boolean(ENABLED, true)) return;
                const int32_t reached = talent_level_reached(u, *levels);
                if (reached < 0) return;
                int32_t& mine = u.talent_levels[size_t(t)];
                if (reached > mine)
                    for (int32_t i = mine; i <= reached; i++)
                        for (const TalentLevel& level : *levels)
                            if (level.level == i) reach(u, t, level);
                if (mine != reached) u.mark_saved();
                mine = reached;
            });
        });
    }
}

}  // namespace

std::optional<TalentTrack> talent_track_named(std::string_view name) {
    if (text::iequals(name, "citizenship")) return TalentTrack::Citizenship;
    if (text::iequals(name, "helper")) return TalentTrack::Helper;
    return std::nullopt;
}

std::string_view talent_track_name(TalentTrack t) { return t == TalentTrack::Citizenship ? "citizenship" : "helper"; }

std::optional<TalentLevel> TalentLevel::parse(std::string_view line) {
    Fields f(line);
    TalentLevel l;
    if (!number(f.next(), l.level) || f.done()) return std::nullopt;
    const std::string_view tasks = f.next(), furniture = f.next(), perks = f.next(), badges = f.next();
    if (!f.done()) return std::nullopt;
    // The loader writes only the tasks and furniture there are: none is an empty field.
    for (const std::string_view t : java_split(tasks, ",")) {
        if (t.empty()) continue;
        const size_t a = t.find(':'), b = t.rfind(':');
        TalentTask task;
        if (a == b || !number(t.substr(0, a), task.achievement_id) || !number(t.substr(b + 1), task.level)) return std::nullopt;
        task.name = std::string(t.substr(a + 1, b - a - 1));
        l.tasks.push_back(std::move(task));
    }
    for (const std::string_view r : java_split(furniture, ",")) {
        if (r.empty()) continue;
        const size_t a = r.find(':'), b = r.rfind(':');
        TalentReward reward;
        if (a == b || !number(r.substr(0, a), reward.definition_id) || !number(r.substr(b + 1), reward.sprite_id)) return std::nullopt;
        reward.name = std::string(r.substr(a + 1, b - a - 1));
        l.furniture.push_back(std::move(reward));
    }
    // Arcturus splits these only when they are not empty.
    if (!perks.empty())
        for (const std::string_view p : java_split(perks, ",")) l.perks.emplace_back(p);
    if (!badges.empty())
        for (const std::string_view b : java_split(badges, ",")) l.badges.emplace_back(b);
    return l;
}

void TalentStore::fetch(TalentTrack t, std::function<void(const Levels*)> done) {
    if (tracks_[size_t(t)]) return done(&*tracks_[size_t(t)]);
    std::vector<std::function<void(const Levels*)>>& waiting = waiting_[size_t(t)];
    waiting.push_back(std::move(done));
    if (waiting.size() > 1) return;  // the reading under way answers it
    const bool queued = core::redis::query({{"LRANGE", talents_key(t), "0", "-1"}}, [this, t](core::redis::Result& r) {
        std::optional<Levels>& track = tracks_[size_t(t)];
        if (r.ok && !r.replies.empty() && !track) {
            Levels levels;
            for (const core::resp::Reply& line : r.replies[0].items)
                if (auto l = line.is_bulk() ? TalentLevel::parse(line.str) : std::nullopt) {
                    levels.push_back(std::move(*l));
                } else {
                    LOGW(TAG, "a line of %s is not a talent level", talents_key(t).c_str());
                }
            track = std::move(levels);
        }
        // Taken out first: a done that asks again finds the track read, or begins a reading of its own.
        for (auto& d : std::exchange(waiting_[size_t(t)], {})) d(r.ok && track ? &*track : nullptr);
    });
    if (!queued) {
        for (auto& d : std::exchange(waiting, {})) d(nullptr);
    }
}

int32_t talent_level_reached(const User& u, const TalentStore::Levels& levels) {
    int32_t reached = -1;
    for (const TalentLevel& level : levels) {
        const bool done = std::ranges::all_of(
            level.tasks, [&u](const TalentTask& t) { return u.achievement_progress(t.achievement_id) >= t.level; });
        if (!done) break;
        reached = std::max(reached, level.level);
    }
    return reached;
}

bool on_talent_track(Hotel& h, Connection& c, Reader& r) {
    const std::string_view name = r.str();
    if (!r.ok()) return false;
    const std::optional<TalentTrack> t = talent_track_named(name);
    if (!t) return true;  // Arcturus's valueOf throws
    h.talents.fetch(*t, [&h, t = *t, user_id = c.user->id](const TalentStore::Levels* levels) {
        User* u = h.users.find_by_id(user_id);
        if (!u || !levels) return;
        core::redis::Command names = {"HMGET", "achievements"};
        for (const TalentLevel& l : *levels)
            for (const TalentTask& task : l.tasks) names.push_back(task.name);
        core::redis::Command enabled = {"HGET", "settings", ENABLED};
        const bool queued = query_for(h, *u, {enabled, names}, [t, levels](Hotel&, User& u, core::redis::Result& res) {
            if (!res.ok) return;
            const core::resp::Reply& on = res.replies[0];
            if (on.is_bulk() && !Settings{std::vector<std::pair<std::string, std::string>>{{ENABLED, on.str}}}.boolean(ENABLED, true)) return;
            std::vector<ShownTask> shown;
            size_t i = 0;
            for (const TalentLevel& l : *levels)
                for (const TalentTask& task : l.tasks) {
                    ShownTask s{&task, std::nullopt};
                    const core::resp::Reply* v = i < res.replies[1].items.size() ? &res.replies[1].items[i] : nullptr;
                    if (Achievement a; v && v->is_bulk() && parse_achievement(task.name, v->str, a)) s.achievement = a;
                    shown.push_back(s);
                    i++;
                }
            send_to(u, TalentTrackComposer{t, u, *levels, shown});
        });
        if (!queued) LOGW(TAG, "Redis queue full: no TalentTrack for user %ld", long(user_id));
    });
    return true;
}

bool on_talent_track_level(Hotel&, Connection& c, Reader& r) {
    const std::string_view name = r.str();
    if (!r.ok()) return false;
    return send(c, TalentTrackLevelComposer{name}), true;
}

void listen_talents(Events& events) { events.listen<AchievementProgressed>(on_progressed); }

}  // namespace hotel
