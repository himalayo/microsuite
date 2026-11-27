// What the client reports the user has done or seen (Arcturus's UserActivityEvent), for the achievements it counts towards.
#pragma once

namespace hotel {

struct Hotel;
struct Connection;
class Reader;

// [str type][str value][str action]: the safety quiz passed ("Quiz", "7") progresses SafetyQuizGraduate; an explanation seen, by its
// action ("forum.can.read.seen", "room.settings.doormode.seen", ...), progresses its SelfMod achievement.
bool on_user_activity(Hotel& h, Connection& c, Reader& r);

}  // namespace hotel
