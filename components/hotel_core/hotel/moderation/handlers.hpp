// The moderation module's packet handlers (routes.cpp routes them).
#pragma once

namespace hotel {

struct Hotel;
struct Connection;
class Reader;

// tool.cpp: lookups and actions of the mod tool.
bool on_mod_user_info(Hotel& h, Connection& c, Reader& r);
bool on_mod_room_info(Hotel& h, Connection& c, Reader& r);
bool on_mod_room_chatlog(Hotel& h, Connection& c, Reader& r);
bool on_mod_user_chatlog(Hotel& h, Connection& c, Reader& r);
bool on_mod_room_visits(Hotel& h, Connection& c, Reader& r);
bool on_mod_message(Hotel& h, Connection& c, Reader& r);
bool on_mod_kick(Hotel& h, Connection& c, Reader& r);
bool on_mod_room_alert(Hotel& h, Connection& c, Reader& r);
bool on_mod_moderate_room(Hotel& h, Connection& c, Reader& r);
bool on_mod_sanction_alert(Hotel& h, Connection& c, Reader& r);
bool on_mod_sanction_mute(Hotel& h, Connection& c, Reader& r);
bool on_mod_sanction_trade_lock(Hotel& h, Connection& c, Reader& r);
bool on_mod_sanction_ban(Hotel& h, Connection& c, Reader& r);

// issues.cpp: the moderators' tickets.
bool on_pick_tickets(Hotel& h, Connection& c, Reader& r);
bool on_release_tickets(Hotel& h, Connection& c, Reader& r);
bool on_close_tickets(Hotel& h, Connection& c, Reader& r);
bool on_ticket_topic(Hotel& h, Connection& c, Reader& r);
bool on_close_ticket_default(Hotel& h, Connection& c, Reader& r);
bool on_ticket_chatlog(Hotel& h, Connection& c, Reader& r);

// reports.cpp: users calling for help, and what they are told of it.
bool on_call_for_help(Hotel& h, Connection& c, Reader& r);
bool on_call_for_help_from_im(Hotel& h, Connection& c, Reader& r);
bool on_call_for_help_from_forum_thread(Hotel& h, Connection& c, Reader& r);
bool on_call_for_help_from_forum_post(Hotel& h, Connection& c, Reader& r);
bool on_pending_calls_for_help(Hotel& h, Connection& c, Reader& r);
bool on_guide_reporting_status(Hotel& h, Connection& c, Reader& r);
bool on_sanction_status(Hotel& h, Connection& c, Reader& r);

}  // namespace hotel
