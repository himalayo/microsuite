#include "hotel/moderation/handlers.hpp"
#include "hotel/moderation/moderation.hpp"
#include "hotel/protocol/packets.hpp"
#include "hotel/protocol/router.hpp"

namespace hotel {

void route_moderation(Router& router) {
    namespace in = packets::in;
    router.add(in::MODTOOL_USER_INFO, on_mod_user_info);
    router.add(in::MODTOOL_ROOM_INFO, on_mod_room_info);
    router.add(in::MODTOOL_ROOM_CHATLOG, on_mod_room_chatlog);
    router.add(in::MODTOOL_USER_CHATLOG, on_mod_user_chatlog);
    router.add(in::MODTOOL_ROOM_VISITS, on_mod_room_visits);
    router.add(in::MODTOOL_TICKET_CHATLOG, on_ticket_chatlog);
    router.add(in::MODTOOL_MESSAGE, on_mod_message);
    router.add(in::MODTOOL_KICK, on_mod_kick);
    router.add(in::MODTOOL_ROOM_ALERT, on_mod_room_alert);
    router.add(in::MODTOOL_MODERATE_ROOM, on_mod_moderate_room);
    router.add(in::MODTOOL_SANCTION_ALERT, on_mod_sanction_alert);
    router.add(in::MODTOOL_SANCTION_MUTE, on_mod_sanction_mute);
    router.add(in::MODTOOL_SANCTION_BAN, on_mod_sanction_ban);
    router.add(in::MODTOOL_SANCTION_TRADE_LOCK, on_mod_sanction_trade_lock);
    router.add(in::MODTOOL_PICK_TICKETS, on_pick_tickets);
    router.add(in::MODTOOL_RELEASE_TICKETS, on_release_tickets);
    router.add(in::MODTOOL_CLOSE_TICKETS, on_close_tickets);
    router.add(in::MODTOOL_TICKET_TOPIC, on_ticket_topic);
    router.add(in::MODTOOL_CLOSE_TICKET_DEFAULT, on_close_ticket_default);
    router.add(in::CALL_FOR_HELP, on_call_for_help);
    router.add(in::CALL_FOR_HELP_FROM_IM, on_call_for_help_from_im);
    router.add(in::CALL_FOR_HELP_FROM_FORUM_THREAD, on_call_for_help_from_forum_thread);
    router.add(in::CALL_FOR_HELP_FROM_FORUM_POST, on_call_for_help_from_forum_post);
    router.add(in::PENDING_CALLS_FOR_HELP, on_pending_calls_for_help);
    router.add(in::GUIDE_REPORTING_STATUS, on_guide_reporting_status);
    router.add(in::SANCTION_STATUS, on_sanction_status);
}

}  // namespace hotel
